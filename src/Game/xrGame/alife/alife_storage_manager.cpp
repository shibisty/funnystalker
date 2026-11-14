////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_storage_manager.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator storage manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "alife_storage_manager.h"
#include "player_profile_hooks.h" // net1276 (GS1)
#include "alife_host_notify.h"
#include "alife_simulator_header.h"
#include "alife_time_manager.h"
#include "alife_spawn_registry.h"
#include "alife_object_registry.h"
#include "alife_graph_registry.h"
#include "alife_group_registry.h"
#include "alife_registry_container.h"
#include "xrServer_Objects_ALife_Monsters.h" // net1279
#include "server/xrServer.h"
#include "level/Level.h"
#include "saved_game_wrapper.h"
#include "Engine/xrEngine/IGame_Persistent.h"
#include "level/save/autosave_manager.h"
#include "Core/xrCore/resources/Resources.h" // net925
#include <atomic>
#include <memory>
#include <thread>

using namespace ALife;

extern XRGAMEPLAY_DATA string_path g_last_saved_game;

namespace
{
struct PendingSave // net925
{
    IWriter* writer = nullptr;
    xr_vector<u8> source;
    u32 source_count = 0;
    u32 dest_count = 0;
    float bg_ms = 0.f;
    string_path name{};
    string_path path{};
    std::atomic<bool> done{false};
};
std::shared_ptr<PendingSave> s_pending_save;
} // namespace

void alife_save_poll(bool wait)
{
    if (!s_pending_save)
        return;
    if (!s_pending_save->done.load(std::memory_order_acquire))
    {
        if (!wait)
            return;
        CTimer t;
        t.Start();
        while (!s_pending_save->done.load(std::memory_order_acquire))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        Msg("~ save: waited %.1f ms for the background write", t.GetElapsed_sec() * 1000.f);
    }
    PendingSave& P = *s_pending_save;
    FS.w_close(P.writer); // регистрация файла в FS - только на главном потоке
#ifdef DEBUG
    Msg("* Game %s is successfully saved to file '%s' (%d bytes compressed to %d)", P.name, P.path, P.source_count,
        P.dest_count + 4);
#else // DEBUG
    Msg("* Game %s is successfully saved to file '%s' (compress+write in background %.1f ms)", P.name, P.path, P.bg_ms);
#endif // DEBUG
    s_pending_save.reset();
}

CALifeStorageManager::~CALifeStorageManager() { alife_save_poll(true); }
void CALifeStorageManager::save(LPCSTR save_name_no_check, bool update_name)
{
    alife_save_poll(true); // net925: предыдущее сохранение - до конца
    pcstr gameSaveExtension = SAVE_EXTENSION;
    if (ShadowOfChernobylMode || ClearSkyMode)
        gameSaveExtension = SAVE_EXTENSION_LEGACY;

    LPCSTR game_saves_path = FS.get_path("$game_saves$")->m_Path;

    string_path save_name;
    strncpy_s(save_name, sizeof(save_name), save_name_no_check,
        sizeof(save_name) - 5 - xr_strlen(gameSaveExtension) - xr_strlen(game_saves_path));

    xr_strcpy(g_last_saved_game, save_name);

    string_path saveBackup;
    xr_strcpy(saveBackup, m_save_name);
    if (save_name[0])
    {
        strconcat(sizeof(m_save_name), m_save_name, save_name, gameSaveExtension);
    }
    else
    {
        if (!xr_strlen(m_save_name))
        {
            Log("There is no file name specified!");
            return;
        }
    }

	//Alundaio: To get the savegame fname to make our own custom save states
    luabind::functor<void> funct1;
    if (GEnv.ScriptEngine->functor("alife_storage_manager.CALifeStorageManager_before_save", funct1))
        funct1((pcstr)m_save_name);
	//-Alundaio

    // net925: состояние мира - в память на главном потоке (его нельзя трогать с фона); сжатие и запись файла - на
    // фоновом потоке xrResources, закрытие файла - alife_save_poll (CLevel::OnFrame) на главном.
    CTimer serialize_timer;
    serialize_timer.Start();
    auto pending = std::make_shared<PendingSave>();
    {
        CMemoryWriter stream;
        header().save(stream);
        time_manager().save(stream);
        spawns().save(stream);
        cse_save_writing = true; // net1279 (GS4): объекты мира - без свойств (SPAWN_VERSION_SAVE)
        // net1282 (GS6): предметы игрока - только в профиле (его пишет домен через player_profile_hooks)
        objects().m_skip_children_of =
            player_profile_hooks::hooks.saved && player_profile_hooks::hooks.writes_profile_of && graph().actor() &&
                player_profile_hooks::hooks.writes_profile_of(graph().actor()->ID) ?
            graph().actor()->ID :
            ALife::INVALID_OBJECT_ID;
        objects().save(stream);
        objects().m_skip_children_of = ALife::INVALID_OBJECT_ID;
        cse_save_writing = false;
        registry().save(stream);

        const u8* src = static_cast<const u8*>(stream.pointer());
        pending->source.assign(src, src + stream.tell());
    }
    pending->source_count = u32(pending->source.size());
    const float serialize_ms = serialize_timer.GetElapsed_sec() * 1000.f;

    xr_strcpy(pending->name, m_save_name);
    FS.update_path(pending->path, "$game_saves$", m_save_name);
    pending->writer = FS.w_open(pending->path);
    if (!pending->writer)
    {
        Msg("! save: cannot open '%s' for writing", pending->path);
        return;
    }
    pending->writer->w_u32(u32(-1));
    pending->writer->w_u32(ALIFE_VERSION);
    pending->writer->w_u32(pending->source_count);
    Msg("~ save: serialize %.1f ms (%u bytes), compress+write in background", serialize_ms, pending->source_count);

    s_pending_save = pending;
    xray::resources::run_background([pending] {
        CTimer t;
        t.Start();
        u32 dest_count = rtc_csize(pending->source_count);
        void* dest_data = xr_malloc(dest_count);
        dest_count = rtc_compress(dest_data, dest_count, pending->source.data(), pending->source_count);
        pending->writer->w(dest_data, dest_count);
        xr_free(dest_data);
        pending->dest_count = dest_count;
        xr_vector<u8>().swap(pending->source);
        pending->bg_ms = t.GetElapsed_sec() * 1000.f;
        pending->done.store(true, std::memory_order_release);
    });

	//Alundaio: To get the savegame fname to make our own custom save states
    luabind::functor<void> funct2;
    if (GEnv.ScriptEngine->functor("alife_storage_manager.CALifeStorageManager_save", funct2))
        funct2((pcstr)m_save_name);
    //-Alundaio

    if (player_profile_hooks::hooks.saved) // net1276 (GS1): профиль игрока - отдельным файлом
        player_profile_hooks::hooks.saved(m_save_name);

    if (!update_name)
        xr_strcpy(m_save_name, saveBackup);
}

// net1279 (GS4): свойства объектов мира - не из сейва: из объекта реестра спавна той же секции (данные уровня), иначе из
// нового объекта секции (конфиг). Старые сейвы (SPAWN_VERSION) их ещё несут - перекрываются так же
void CALifeStorageManager::restore_spawn_properties()
{
    CTimer t;
    t.Start();
    u32 from_spawn = 0, from_section = 0;
    u32 old_differs = 0; // net1282 (GS6): старый сейв нёс свойство, отличное от all.spawn/секции
    for (auto& [id, object] : objects().objects())
    {
        // net1280: у всех объектов из all.spawn - custom_data и свойства класса оттуда; созданным в игре свойства уже
        // дал конструктор по секции (сейв 129 их не перезаписывает) - новый объект секции нужен только для старых сейвов
        const CSE_Abstract* source = nullptr;
        CSE_Abstract* fresh = nullptr;
        if (object->m_tSpawnID != ALife::_SPAWN_ID(-1))
            if (const auto* vertex = spawns().spawns().vertex(object->m_tSpawnID))
                if (!xr_strcmp(vertex->data()->object().s_name, object->s_name))
                    source = &vertex->data()->object();
        if (source)
            ++from_spawn;
        else
        {
            if (!object->has_spawn_properties() || object->m_wVersion >= SPAWN_VERSION_SAVE)
                continue;
            fresh = F_entity_Create(object->s_name.c_str());
            source = fresh;
            ++from_section;
        }
        if (source && object->m_wVersion < SPAWN_VERSION_SAVE && source->m_ini_string != object->m_ini_string)
        {
            if (old_differs < 5)
                Msg("~ net1282 save: [%s] '%s' - custom_data in the save differs from %s, replaced", object->name_replace(),
                    object->s_name.c_str(), fresh ? "section" : "all.spawn");
            ++old_differs;
        }
        if (source)
            object->copy_spawn_properties(*source);
        if (fresh)
            F_entity_Destroy(fresh);
    }
    Msg("* net1279 save: spawn properties restored - %u from all.spawn, %u from sections, %u old differed (%.1f ms)",
        from_spawn, from_section, old_differs, t.GetElapsed_sec() * 1000.f);
}

void CALifeStorageManager::load(void* buffer, const u32& buffer_size, LPCSTR file_name)
{
	//Alundaio: So we can get the fname to make our own custom save states
    luabind::functor<void> funct;
    if (GEnv.ScriptEngine->functor("alife_storage_manager.CALifeStorageManager_load", funct))
        funct(file_name);
	//-Alundaio

    IReader source(buffer, buffer_size);
    header().load(source);
    time_manager().load(source);
    spawns().load(source, file_name);
    graph().on_load();
    objects().load(source);
    restore_spawn_properties(); // net1279 (GS4)

    VERIFY(can_register_objects());
    can_register_objects(false);

    for (auto& object : objects().objects())
    {
        ALife::_OBJECT_ID id = object.second->ID;
        object.second->ID = server().PerformIDgen(id);
        VERIFY(id == object.second->ID);
        register_object(object.second, false);
    }

    registry().load(source);

    can_register_objects(true);

    for (auto& object : objects().objects())
        object.second->on_register();

    if (!g_pGameLevel)
        return;

    if (g_alife_on_game_loaded)
        g_alife_on_game_loaded();

	//Neloreck: For consistency with before/after save callbacks.
    luabind::functor<void> funct2;
    if (GEnv.ScriptEngine->functor("alife_storage_manager.CALifeStorageManager_after_load", funct2))
        funct2(file_name);
	//-Neloreck
}

bool CALifeStorageManager::load(LPCSTR save_name_no_check)
{
    alife_save_poll(true); // net925
    pcstr gameSaveExtension = SAVE_EXTENSION;
    if (ShadowOfChernobylMode || ClearSkyMode)
        gameSaveExtension = SAVE_EXTENSION_LEGACY;

    LPCSTR game_saves_path = FS.get_path("$game_saves$")->m_Path;

    string_path save_name;
    strncpy_s(save_name, sizeof(save_name), save_name_no_check,
        sizeof(save_name) - 5 - xr_strlen(gameSaveExtension) - xr_strlen(game_saves_path));

    CTimer timer;
    timer.Start();

    string_path saveBackup;
    xr_strcpy(saveBackup, m_save_name);
    if (!save_name[0])
    {
        if (!xr_strlen(m_save_name))
        {
            Log("There is no file name specified!");
            return false;
        }
    }
    else
    {
        strconcat(sizeof(m_save_name), m_save_name, save_name, gameSaveExtension);
    }
    string_path file_name;
    FS.update_path(file_name, "$game_saves$", m_save_name);

    xr_strcpy(g_last_saved_game, save_name);
    xrDebug::SetBugReportFile(file_name);

    IReader* stream = FS.r_open(file_name);
    if (!stream)
    {
        Msg("* Cannot open saved game %s", file_name);
        xr_strcpy(m_save_name, saveBackup);
        return false;
    }

    constexpr pcstr mismatch = "Saved game version mismatch or saved game is corrupted";
    const bool gameSaveIsValid = CSavedGameWrapper::valid_saved_game(*stream);
    VERIFY3(gameSaveIsValid, mismatch, file_name);

    if (!gameSaveIsValid)
    {
        Msg("! %s [%s]", mismatch, file_name);

        xr_strcpy(m_save_name, saveBackup);
        return false;
    }

    string512 temp;
    strconcat(temp, StringTable().translate("st_loading_saved_game").c_str(),
        " \"", save_name, gameSaveExtension, "\"");

    g_pGamePersistent->LoadTitle(temp);

    unload();
    reload(m_section);

    const u32 source_count = stream->r_u32();
    void* source_data = xr_malloc(source_count);
    rtc_decompress(source_data, source_count, stream->pointer(), stream->length() - 3 * sizeof(u32));
    FS.r_close(stream);
    load(source_data, source_count, file_name);
    xr_free(source_data);

    groups().on_after_game_load();

    VERIFY(graph().actor());

    if (player_profile_hooks::hooks.loaded) // net1276 (GS1): сверка профиля игрока с миром - после спавна актёра
        player_profile_hooks::hooks.loaded(m_save_name);

    Msg("* Game %s is successfully loaded from file '%s' (%.3fs)", save_name, file_name, timer.GetElapsed_sec());

    return (true);
}

void CALifeStorageManager::save(NET_Packet& net_packet)
{
    CTimer t; // net925: разбор времени сохранения
    t.Start();
    prepare_objects_for_save();
    Msg("~ save: prepare objects (net_Save, script binders) %.1f ms", t.GetElapsed_sec() * 1000.f);

    shared_str game_name;
    net_packet.r_stringZ(game_name);
    save(game_name.c_str(), !!net_packet.r_u8());
}

void CALifeStorageManager::prepare_objects_for_save()
{
    Level().ClientSend();
    Level().ClientSave();
}
