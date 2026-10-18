////////////////////////////////////////////////////////////////////////////
//	Module 		: sound_player.cpp
//	Created 	: 27.12.2003
//  Modified 	: 27.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Sound player
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "sound_player.h"
#include "xrCore/Threading/ScopeLock.hpp"
#include "xrCore/Threading/Lock.hpp"
#include "xrScriptEngine/script_engine.hpp"
#include "ai/stalker/ai_stalker_space.h"
#include "ai/ai_space.h"
#include "xrEngine/xr_object.h"
#include "xrCore/Animation/Bone.hpp"
#include "Include/xrRender/Kinematics.h"
#include "xrEngine/profiler.h"
#include "sound_collection_storage.h"
#include "level/spawn_census.h" // net229
#include "ai/stalker/stalker_voice_warmup.h" // net227
#include <atomic>
#include <memory>
#include "Common/object_broker.h"
#include "mp/client/world_sound.h" // net197
#include "mp/server/world_sound.h" // net197

int g_snd_defer = 1; // net919 (RS2): коллекции монстров без прогрева - отложить до прогрева (0 - грузить сразу)

CSoundPlayer::CSoundPlayer(IGameObject* object)
{
    VERIFY(object);
    m_object = object;
    seed(u32(CPU::QPC() & 0xffffffff));
    m_sound_prefix = "";
}

CSoundPlayer::~CSoundPlayer() { clear(); }

// net197: голос, который запустил сервер, слышат и клиенты - сервер сообщает
// о запуске и о прерывании (конец звука клиент видит сам).
void CSoundPlayer::CSoundSingle::play_at_pos(IGameObject* object, const Fvector& position)
{
    m_sound->play_at_pos(object, position);
    m_started = true;
    if (const std::optional<mp::ServerAuthority> server = mp::as_server())
        m_net_id = mp::server::world_sound::play(*server, mp::protocol::WorldSoundSource::voice, *m_sound, object,
            position, m_bone_name.c_str(), 0, 0.f);
}

void CSoundPlayer::CSoundSingle::destroy()
{
    VERIFY(m_sound);
    if (m_sound->_feedback())
    {
        m_sound->stop();
        if (m_net_id)
            if (const std::optional<mp::ServerAuthority> server = mp::as_server())
                mp::server::world_sound::stop(*server, m_net_id, false); // net197: прерван
    }

    xr_delete(m_sound);
}
void CSoundPlayer::clear()
{
    m_deferred.clear(); // net919
    m_sounds.clear();

    xr_vector<CSoundSingle>::iterator I = m_playing_sounds.begin();
    xr_vector<CSoundSingle>::iterator E = m_playing_sounds.end();
    for (; I != E; ++I)
        (*I).destroy();

    m_playing_sounds.clear();

    m_sound_mask = 0;
}

void CSoundPlayer::reinit() {}
void CSoundPlayer::reload(LPCSTR section)
{
    VERIFY(m_playing_sounds.empty());
    clear();
    m_sound_prefix = "";
}

void CSoundPlayer::unload()
{
    remove_active_sounds(u32(-1));
    VERIFY(m_playing_sounds.empty());
}

u32 CSoundPlayer::add(LPCSTR prefix, u32 max_count, ESoundTypes type, u32 priority, u32 mask, u32 internal_type,
    LPCSTR bone_name, CSound_UserDataPtr data)
{
    SOUND_COLLECTIONS::iterator I = m_sounds.find(internal_type);
    if (m_sounds.end() != I)
        return (0);

    CSoundCollectionParamsFull sound_params;
    sound_params.m_priority = priority;
    sound_params.m_synchro_mask = mask;
    sound_params.m_bone_name = bone_name;
    sound_params.m_sound_prefix = prefix;
    sound_params.m_sound_player_prefix = m_sound_prefix;
    sound_params.m_max_count = max_count;
    sound_params.m_type = type;
    sound_params.m_data = data;

    // net919 (RS2, resources_plan.md §0): без префикса игрока (монстры) - если файлы коллекции ещё не прогреты, не
    // грузить их в кадре: прогрев на потоке голосов, коллекция добавится, когда он кончится (flush_deferred из update).
    // До тех пор звуков этого типа нет (play молчит) - лучше на миг тишина, чем фриз кадра
    if (!m_sound_prefix.size() && g_snd_defer)
    {
        const CSoundCollectionParams& p = sound_params;
        if (CSoundCollection::prefetch_async(p) || !CSoundCollection::prefetch_ready(p))
        {
            for (const auto& d : m_deferred)
                if (d.second == internal_type)
                    return 0;
            m_deferred.emplace_back(sound_params, internal_type);
            return 0;
        }
    }
    add_now(sound_params, internal_type);
    const auto it = m_sounds.find(internal_type);
    return it != m_sounds.end() && it->second.second ? u32(it->second.second->m_sounds.size()) : 0;
}

void CSoundPlayer::add_now(const CSoundCollectionParamsFull& sound_params, u32 internal_type)
{
    if (m_sounds.find(internal_type) != m_sounds.end())
        return;
    typedef CSoundCollectionStorage::SOUND_COLLECTION_PAIR SOUND_COLLECTION_PAIR;
    // net229: первая коллекция с такими параметрами грузит файлы, дальше - из хранилища
    spawn_census::Part census_part("sounds", sound_params.m_sound_prefix.c_str(), &spawn_census::Parts::sounds_ns,
        &spawn_census::Parts::sounds_n);
    const SOUND_COLLECTION_PAIR& pair = sound_collection_storage().object(sound_params);
    VERIFY(pair.first == (CSoundCollectionParams&)sound_params);
    VERIFY(pair.second);
    m_sounds.emplace(internal_type, std::make_pair(sound_params, pair.second));
}

void CSoundPlayer::flush_deferred()
{
    for (size_t i = 0; i < m_deferred.size();)
    {
        if (!CSoundCollection::prefetch_ready(m_deferred[i].first))
        {
            ++i;
            continue;
        }
        add_now(m_deferred[i].first, m_deferred[i].second);
        m_deferred[i] = m_deferred.back();
        m_deferred.pop_back();
    }
}

void CSoundPlayer::remove(u32 internal_type)
{
    // net919: отложенная коллекция ещё не добавлена - убрать из ожидания
    for (size_t i = 0; i < m_deferred.size(); ++i)
        if (m_deferred[i].second == internal_type)
        {
            m_deferred[i] = m_deferred.back();
            m_deferred.pop_back();
            return;
        }
    SOUND_COLLECTIONS::iterator I = m_sounds.find(internal_type);
    VERIFY(m_sounds.end() != I);
    if (I != m_sounds.end())
        m_sounds.erase(I);
}

bool CSoundPlayer::check_sound_legacy(u32 internal_type) const
{
    SOUND_COLLECTIONS::const_iterator J = m_sounds.find(internal_type);
    if (m_sounds.end() == J)
    {
#ifdef DEBUG
        GEnv.ScriptEngine->script_log(LuaMessageType::Message,
            "Can't find sound with internal type %d (sound_script = %d)", internal_type,
            StalkerSpace::eStalkerSoundScript);
#endif
        return (false);
    }

    VERIFY(m_sounds.end() != J);
    const CSoundCollectionParamsFull& sound = (*J).second.first;
    if (sound.m_synchro_mask & m_sound_mask)
        return (false);

    xr_vector<CSoundSingle>::const_iterator I = m_playing_sounds.begin();
    xr_vector<CSoundSingle>::const_iterator E = m_playing_sounds.end();
    for (; I != E; ++I)
        if ((*I).m_synchro_mask & sound.m_synchro_mask)
            if ((*I).m_priority <= sound.m_priority)
                return (false);
    return (true);
}

void CSoundPlayer::update(float time_delta)
{
    START_PROFILE("Sound Player")
    if (!m_deferred.empty()) // net919
        flush_deferred();
    remove_inappropriate_sounds(m_sound_mask);
    update_playing_sounds();
    STOP_PROFILE
}

void CSoundPlayer::remove_inappropriate_sounds(u32 sound_mask)
{
    m_playing_sounds.erase(
        std::remove_if(m_playing_sounds.begin(), m_playing_sounds.end(), CInappropriateSoundPredicate(sound_mask)),
        m_playing_sounds.end());
}

void CSoundPlayer::update_playing_sounds()
{
    xr_vector<CSoundSingle>::iterator I = m_playing_sounds.begin();
    xr_vector<CSoundSingle>::iterator E = m_playing_sounds.end();
    for (; I != E; ++I)
    {
        if ((*I).m_sound->_feedback())
            (*I).m_sound->_feedback()->set_position(compute_sound_point(*I));
        else if (!(*I).started() && (Device.dwTimeGlobal >= (*I).m_start_time))
            (*I).play_at_pos(m_object, compute_sound_point(*I));
    }
}

bool CSoundPlayer::need_bone_data() const
{
    xr_vector<CSoundSingle>::const_iterator I = m_playing_sounds.begin();
    xr_vector<CSoundSingle>::const_iterator E = m_playing_sounds.end();
    for (; I != E; ++I)
    {
        if ((*I).m_sound->_feedback())
            return (true);
        else if (!(*I).started() && (Device.dwTimeGlobal >= (*I).m_start_time))
            return (true);
    }
    return (false);
}

void CSoundPlayer::play(
    u32 internal_type, u32 max_start_time, u32 min_start_time, u32 max_stop_time, u32 min_stop_time, u32 id)
{
    // net197: у марионетки сервера голоса приходят от сервера
    // (mp/client/world_sound.h) - свой звук дал бы второй голос.
    if (const std::optional<mp::ClientView> client = mp::as_client())
        if (mp::client::world_sound::suppress_puppet_voice(*client, *m_object))
            return;

    if (!check_sound_legacy(internal_type))
        return;

    SOUND_COLLECTIONS::iterator I = m_sounds.find(internal_type);
    VERIFY(m_sounds.end() != I);
    CSoundCollectionParamsFull& sound = (*I).second.first;
    if ((*I).second.second->m_sounds.empty())
    {
#ifdef DEBUG
        Msg("- There are no sounds in sound collection \"%s\" with internal type %d (sound_script = %d)",
            sound.m_sound_prefix.c_str(), internal_type, StalkerSpace::eStalkerSoundScript);
#endif
        return;
    }

    remove_inappropriate_sounds(sound.m_synchro_mask);

    CSoundSingle sound_single;
    (CSoundParams&)sound_single = (CSoundParams&)sound;
    sound_single.m_bone_id = smart_cast<IKinematics*>(m_object->Visual())->LL_BoneID(sound.m_bone_name);
    R_ASSERT(sound_single.m_bone_id != BI_NONE);

    sound_single.m_sound = xr_new<ref_sound>();
    /**
    sound_single.m_sound->clone	(
        *(*I).second.second->m_sounds[
            id == u32(-1)
            ?
            (*I).second.second->random(
                (*I).second.second->m_sounds.size()
            )
            :
            id
        ],
        st_Effect,
        sg_SourceType
    );
    **/
    sound_single.m_sound->clone((*I).second.second->random(id), st_Effect, sg_SourceType);

    // net145: без звукового устройства (-nosound) CSoundRender_Core::create
    // возвращает nullptr, коллекция состоит из пустых ref_sound, а clone() от
    // пустого молча оставляет p_ пустым. Дальше стояли два разыменования
    // _get()-> и VERIFY(_handle()) - в Release это чтение нуля. Так упал
    // безголовый сервер на первом же попадании по сталкеру: CAI_Stalker::Hit
    // -> play(eStalkerSoundInjuring) (логи 22.09 16:54 и 23.09 03:46, оба
    // прогона). Семейство net124/net135: VERIFY вместо проверки.
    if (!sound_single.m_sound->_get())
    {
        xr_delete(sound_single.m_sound);
        return;
    }

    sound_single.m_sound->_get()->g_object = m_object;
    sound_single.m_sound->_get()->g_userdata = (*I).second.first.m_data;

    VERIFY(max_start_time >= min_start_time);
    VERIFY(max_stop_time >= min_stop_time);
    u32 random_time = 0;

    if (max_start_time)
        random_time = (max_start_time > min_start_time) ? random(max_start_time - min_start_time) + min_start_time :
                                                          max_start_time;

    sound_single.m_start_time = Device.dwTimeGlobal + random_time;

    random_time = 0;
    if (max_stop_time)
        random_time =
            (max_stop_time > min_stop_time) ? random(max_stop_time - min_stop_time) + min_stop_time : max_stop_time;

    sound_single.m_stop_time =
        sound_single.m_start_time + iFloor(sound_single.m_sound->get_length_sec() * 1000.0f) + random_time;
    m_playing_sounds.push_back(sound_single);

    if (Device.dwTimeGlobal >= m_playing_sounds.back().m_start_time)
        m_playing_sounds.back().play_at_pos(m_object, compute_sound_point(m_playing_sounds.back()));
}

IC Fvector CSoundPlayer::compute_sound_point(const CSoundSingle& sound)
{
    Fmatrix l_tMatrix;
    l_tMatrix.mul_43(m_object->XFORM(),
        smart_cast<IKinematics*>(m_object->Visual())->LL_GetBoneInstance(sound.m_bone_id).mTransform);
    return (l_tMatrix.c);
}

namespace
{
// Which files a collection is built from is a pure function of its params, but
// finding them costs up to 30 x 100 FS.exist() probes - ~12 ms per voice, on
// the game thread, in the middle of a frame. The warm task (CAI_Stalker) runs
// enumerate() on a worker; the answer is kept here so the collection ctor can
// skip the probing entirely.
//
// Only the names are shared. Building the collection itself stays on the game
// thread: CSoundCollectionStorage hands out references into a vector it may
// reallocate, which is not safe to touch from two threads.
Lock s_names_lock;
xr_unordered_map<xr_string, xr_vector<xr_string>> s_names_cache;

xr_string NamesKey(const CSoundPlayer::CSoundCollectionParams& params)
{
    string256 tail;
    xr_sprintf(tail, "|%u|%u", params.m_max_count, u32(params.m_type));
    xr_string key(params.m_sound_prefix.c_str() ? params.m_sound_prefix.c_str() : "");
    key += "|";
    key += params.m_sound_player_prefix.c_str() ? params.m_sound_player_prefix.c_str() : "";
    key += tail;
    return key;
}

bool CachedNames(const CSoundPlayer::CSoundCollectionParams& params, xr_vector<xr_string>& out)
{
    ScopeLock scope(&s_names_lock);
    const auto it = s_names_cache.find(NamesKey(params));
    if (it == s_names_cache.end())
        return false;
    out = it->second; // copied under the lock: a rehash would dangle a reference
    return true;
}
} // namespace

void CSoundPlayer::CSoundCollection::enumerate(const CSoundCollectionParams& params, xr_vector<xr_string>& names)
{
    // Both prefixes go into _GetItemCount and strconcat below, and an empty
    // shared_str yields nullptr rather than "" (xrstring.h). This runs on a
    // worker, where a null dereference is a bare access violation with no
    // context - so refuse the work here instead of crashing inside a string
    // routine.
    pcstr const sound_prefix = params.m_sound_prefix.c_str();
    // net918: у монстров префикса игрока нет (пустой shared_str - nullptr) - это "", а не отказ
    pcstr const player_prefix = params.m_sound_player_prefix.c_str() ? params.m_sound_player_prefix.c_str() : "";
    if (!sound_prefix)
        return;

    for (int j = 0, N = _GetItemCount(sound_prefix); j < N; ++j)
    {
        string_path fn, s, temp;
        pstr S = (pstr)&s;
        _GetItem(sound_prefix, j, temp);
        strconcat(sizeof(s), S, player_prefix, temp);
        // net200: звук в любом формате (.wav .flac .mp3 .ogg), не только .ogg
        if (sound_file_exist(fn, S))
            names.emplace_back(S);
        for (u32 i = 0; i < params.m_max_count; ++i)
        {
            string256 name;
            xr_sprintf(name, "%s%d", S, i);
            if (sound_file_exist(fn, name))
                names.emplace_back(name);
        }
    }

    ScopeLock scope(&s_names_lock);
    s_names_cache[NamesKey(params)] = names;
}

// net227: прогрев коллекций скриптов (sound_theme.process_pending_sound).
// Замер net226: actor_binder:update на сервере стоял 20-300 мс в init_npc ->
// npc:add_sound - перебор до 64 вариантов в 4 форматах и загрузка источников на
// игровом потоке. Параметры живут здесь, на игровом потоке: shared_str нельзя
// ни создавать, ни отпускать на воркере (глобальный замок str_container и
// счётчик ссылок); задача получает только указатель и читает c_str().
namespace
{
std::atomic<int> s_script_warm_pending{0};
// net919: ключи коллекций, чей прогрев поставлен и ещё не кончился (главный поток пишет при постановке, поток прогрева
// снимает в конце - под замком)
Lock s_warm_keys_lock;
xr_unordered_map<xr_string, bool> s_warm_keys;
xr_vector<std::unique_ptr<CSoundPlayer::CSoundCollectionParams>> s_script_warm_params;
xr_unordered_map<xr_string, bool> s_script_warm_requested;
} // namespace

bool CSoundPlayer::CSoundCollection::prefetch_async(const CSoundCollectionParams& params)
{
    if (!params.m_sound_prefix.c_str()) // net918: пустой префикс игрока (монстры) - допустим
        return false;
    const xr_string key = NamesKey(params);
    if (!s_script_warm_requested.emplace(key, true).second)
        return false;
    xr_vector<xr_string> cached;
    if (CachedNames(params, cached))
        return false; // уже прогрета (например, прогревом голоса сталкера)

    s_script_warm_params.emplace_back(std::make_unique<CSoundCollectionParams>(params));
    const CSoundCollectionParams* const job = s_script_warm_params.back().get();
    s_script_warm_pending.fetch_add(1, std::memory_order_relaxed);
    {
        ScopeLock scope(&s_warm_keys_lock); // net919
        s_warm_keys[key] = true;
    }
    sound_prefetch_begin();
    stalker_voice_warmup::enqueue([job, key] {
        xr_vector<xr_string> names;
        ISoundManager* const snd = GEnv.Sound;
        if (snd && !stalker_voice_warmup::cancel_requested())
        {
            enumerate(*job, names);
            for (const auto& name : names)
            {
                if (!GEnv.Sound || stalker_voice_warmup::cancel_requested())
                    break;
                snd->prefetch(name.c_str());
            }
        }
        {
            ScopeLock scope(&s_warm_keys_lock); // net919: прогрев этой коллекции кончился
            s_warm_keys.erase(key);
        }
        stalker_voice_warmup::finished();
        sound_prefetch_end();
        s_script_warm_pending.fetch_sub(1, std::memory_order_release);
    });
    return true;
}

bool CSoundPlayer::CSoundCollection::prefetch_ready(const CSoundCollectionParams& params)
{
    ScopeLock scope(&s_warm_keys_lock);
    return s_warm_keys.find(NamesKey(params)) == s_warm_keys.end();
}

bool CSoundPlayer::CSoundCollection::prefetch_pending()
{
    if (s_script_warm_pending.load(std::memory_order_acquire) > 0)
        return true;
    s_script_warm_params.clear(); // все задачи вышли - параметры больше никто не читает
    return false;
}

void CSoundPlayer::CSoundCollection::prefetch_reset()
{
    s_script_warm_requested.clear();
    if (s_script_warm_pending.load(std::memory_order_acquire) == 0)
        s_script_warm_params.clear();
}

CSoundPlayer::CSoundCollection::CSoundCollection(const CSoundCollectionParams& params)
    : m_last_sound_id(u32(-1))
{
    seed(u32(CPU::QPC() & 0xffffffff));
    m_sounds.clear();

    // Warmed by a worker? Then the file list is known and no probing is needed.
    xr_vector<xr_string> cached;
    if (CachedNames(params, cached))
    {
        m_sounds.reserve(cached.size());
        for (const auto& name : cached)
        {
            if (ref_sound* sound = add(params.m_type, name.c_str()))
                m_sounds.push_back(sound);
        }
        return;
    }

    for (int j = 0, N = _GetItemCount(params.m_sound_prefix.c_str()); j < N; ++j)
    {
        string_path fn, s, temp;
        pstr S = (pstr)&s;
        _GetItem(params.m_sound_prefix.c_str(), j, temp);
        strconcat(sizeof(s), S, params.m_sound_player_prefix.c_str(), temp);
        if (sound_file_exist(fn, S))
        {
            ref_sound* temp = add(params.m_type, S);
            if (temp)
                m_sounds.push_back(temp);
        }
        for (u32 i = 0; i < params.m_max_count; ++i)
        {
            string256 name;
            xr_sprintf(name, "%s%d", S, i);
            if (sound_file_exist(fn, name))
            {
                ref_sound* temp = add(params.m_type, name);
                if (temp)
                    m_sounds.push_back(temp);
            }
        }
    }
#ifdef DEBUG
    if (m_sounds.empty())
        Msg("- There are no sounds with prefix %s", params.m_sound_prefix.c_str());
#endif
}

CSoundPlayer::CSoundCollection::~CSoundCollection()
{
#ifdef DEBUG
    xr_vector<ref_sound*>::iterator I = m_sounds.begin();
    xr_vector<ref_sound*>::iterator E = m_sounds.end();
    for (; I != E; ++I)
    {
        VERIFY(*I);
        VERIFY(!(*I)->_feedback());
    }
#endif
    delete_data(m_sounds);
}

const ref_sound& CSoundPlayer::CSoundCollection::random(u32 id)
{
    VERIFY(!m_sounds.empty());

    if (id != u32(-1) && id < m_sounds.size())
    {
        m_last_sound_id = id;
        return (*m_sounds[id]);
    }

    if (m_sounds.size() <= 2)
    {
        m_last_sound_id = CRandom32::random(m_sounds.size());
        return (*m_sounds[m_last_sound_id]);
    }

    u32 result;
    do
    {
        result = CRandom32::random(m_sounds.size());
    } while (result == m_last_sound_id);

    m_last_sound_id = result;
    return *m_sounds[result];
}
