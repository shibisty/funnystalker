////////////////////////////////////////////////////////////////////////////
//  Module      : ai_space.h
//  Created     : 12.11.2003
//  Modified    : 12.11.2003
//  Author      : Dmitriy Iassenev
//  Description : AI space class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA

#include "Game/xrAICore/Navigation/game_graph.h"
#include "Game/xrAICore/Navigation/game_level_cross_table.h"
#include "Game/xrAICore/Navigation/level_graph.h"
#include "Game/xrAICore/Navigation/graph_engine.h"
#include "ai/eval/ef_storage.h"
#include "ai_space.h"
#include "ai/cover/cover_manager.h"
#include "ai/cover/cover_point.h"
#include "Engine/xrEngine/script/script_engine.hpp"
#include "object_factory.h"
#include "alife/alife_simulator.h"
#include "ai/moving_objects/moving_objects.h"
#include "ai/doors/doors_manager.h"

XRGAMEPLAY_DATA CAI_Space* g_ai_space;

CAI_Space& CAI_Space::GetInstance()
{
    if (!g_ai_space)
    {
        ZoneScopedN("Create AI Space");
        g_ai_space = xr_new<CAI_Space>();
        g_ai_space->init();
    }
    return *g_ai_space;
}

void CAI_Space::init()
{
    ZoneScoped;

    R_ASSERT(!m_inited);

    if (!GEnv.isDedicatedServer)
    {
        AISpaceBase::Initialize();

        m_ef_storage = xr_make_unique<CEF_Storage>();
        m_cover_manager = xr_make_unique<CCoverManager>();
        m_moving_objects = xr_make_unique<::moving_objects>();

        VERIFY(!GEnv.ScriptEngine);
        GEnv.ScriptEngine = xr_new<CScriptEngine>(false, true);
        RestartScriptEngine();
    }

    m_inited = true;
}

CAI_Space::CAI_Space() = default; // net1257

CAI_Space::~CAI_Space()
{
    ZoneScoped;

    if (GEnv.ScriptEngine != nullptr)
    {
        m_events_notifier.FireEvent(EVENT_SCRIPT_ENGINE_RESET);
    }

    unload();
    xr_delete(GEnv.ScriptEngine); // XXX: wrapped into try..catch(...) in vanilla source
}

void CAI_Space::RegisterScriptClasses()
{
    ZoneScoped;

#ifdef DBG_DISABLE_SCRIPTS
    return;
#else
    string_path S;
    FS.update_path(S, "$game_config$", "script.ltx");
    CInifile* l_tpIniFile = xr_new<CInifile>(S);
    R_ASSERT(l_tpIniFile);
    if (!l_tpIniFile->section_exist("common"))
    {
        xr_delete(l_tpIniFile);
        return;
    }
    shared_str registrators = READ_IF_EXISTS(l_tpIniFile, r_string, "common", "class_registrators", "");
    xr_delete(l_tpIniFile);
    u32 registratorCount = _GetItemCount(registrators.c_str());
    string256 I;
    for (u32 i = 0; i < registratorCount; i++)
    {
        _GetItem(registrators.c_str(), i, I);
        luabind::functor<void> result;
        if (!GEnv.ScriptEngine->functor(I, result))
        {
            GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Cannot load class registrator %s!", I);
            continue;
        }
        result(const_cast<CObjectFactory*>(&object_factory()));
    }
#endif
}

void CAI_Space::LoadCommonScripts()
{
    ZoneScoped;

#ifdef DBG_DISABLE_SCRIPTS
    return;
#else
    string_path S;
    FS.update_path(S, "$game_config$", "script.ltx");
    CInifile* l_tpIniFile = xr_new<CInifile>(S);
    R_ASSERT(l_tpIniFile);
    if (!l_tpIniFile->section_exist("common"))
    {
        xr_delete(l_tpIniFile);
        return;
    }
    if (l_tpIniFile->line_exist("common", "script"))
    {
        shared_str scriptString = l_tpIniFile->r_string("common", "script");
        u32 scriptCount = _GetItemCount(scriptString.c_str());
        string256 scriptName;
        for (u32 i = 0; i < scriptCount; i++)
        {
            _GetItem(scriptString.c_str(), i, scriptName);
            GEnv.ScriptEngine->load_file(scriptName, CScriptEngine::GlobalNamespace);
        }
    }
    xr_delete(l_tpIniFile);
#endif
}

void CAI_Space::SetupScriptEngine()
{
    ZoneScoped;

    GEnv.ScriptEngine->init(xray::script_export::node::export_all, true);
    RegisterScriptClasses();
    object_factory().register_script();
    LoadCommonScripts();

#ifndef MASTER_GOLD
    g_object_factory->init_spawn_data();
#endif
}

void CAI_Space::RestartScriptEngine()
{
    ZoneScoped;

    if (GEnv.ScriptEngine != nullptr)
    {
        m_events_notifier.FireEvent(EVENT_SCRIPT_ENGINE_RESET);
    }

    SetupScriptEngine();
#ifdef DEBUG
    get_moving_objects().clear();
#endif // DEBUG

    if (GEnv.ScriptEngine != nullptr)
    {
        m_events_notifier.FireEvent(EVENT_SCRIPT_ENGINE_STARTED);
    }
}

void CAI_Space::load(LPCSTR level_name)
{
    ZoneScoped;

    VERIFY(m_game_graph);

    unload(true);

#ifdef DEBUG
    Memory.mem_compact();
    u32 mem_usage = Memory.mem_usage();
    CTimer timer;
    timer.Start();
#endif
    AISpaceBase::Load(level_name);
    m_cover_manager->compute_static_cover();
    m_moving_objects->on_level_load();

    m_doors_manager.reset(xr_new<::doors::manager>(level_graph().header().box()));

#ifdef DEBUG
    Msg("* Loading ai space is successfully completed (%.3fs, %7.3f Mb)", timer.GetElapsed_sec(),
        float(Memory.mem_usage() - mem_usage) / 1048576.0);
#endif
}

void CAI_Space::unload(bool reload)
{
    if (GEnv.isDedicatedServer)
        return;

    ZoneScoped;

    GEnv.ScriptEngine->unload();
    m_doors_manager.reset(nullptr);
    AISpaceBase::Unload(reload);
    if (!reload)
        unload_game_graph();
}

// Game graph из файла спавна, без A-Life. Повторяет CALifeSpawnRegistry::load:
// у спавнов CS/CoP граф лежит в чанке 4, у SoC - отдельным game.graph.
// net1423: дополненный граф клиента без A-Life (см. world_levels_augment_graph) - один на процесс, как m_own_game_graph
IReader* world_levels_augment_graph(IReader& chunk, u8*& buffer); // alife/alife_spawn_registry.cpp
static IReader* s_own_extended_graph = nullptr;
static u8* s_own_extended_buffer = nullptr;

void CAI_Space::load_game_graph(LPCSTR spawn_name)
{
    VERIFY(!m_game_graph);
    VERIFY(!m_alife_simulator);
    VERIFY(!m_own_game_graph);

    string_path file_name;
    R_ASSERT3(FS.exist(file_name, "$game_spawn$", spawn_name, ".spawn"), "Can't find spawn file:", spawn_name);
    m_own_graph_file = FS.r_open(file_name);
    m_own_graph_chunk = m_own_graph_file->open_chunk(4);
    if (m_own_graph_chunk)
    {
        // net1423: тот же дополненный граф, что у хоста (уровни с диска), - иначе номера вершин и уровней разойдутся
        s_own_extended_graph = world_levels_augment_graph(*m_own_graph_chunk, s_own_extended_buffer);
        m_own_game_graph = xr_new<CGameGraph>(s_own_extended_graph ? *s_own_extended_graph : *m_own_graph_chunk);
    }
    else
    {
        FS.r_close(m_own_graph_file);
        FS.update_path(file_name, "$game_data$", GRAPH_NAME);
        m_own_game_graph = xr_new<CGameGraph>(file_name);
    }
    SetGameGraph(m_own_game_graph);
    Msg("* ai space: game graph loaded from '%s' without alife (%u vertices)", spawn_name,
        game_graph().header().vertex_count());
}

void CAI_Space::unload_game_graph()
{
    if (!m_own_game_graph)
        return;
    VERIFY(m_game_graph == m_own_game_graph);
    SetGameGraph(nullptr);
    xr_delete(m_own_game_graph);
    xr_delete(s_own_extended_graph); // net1423
    xr_free(s_own_extended_buffer);
    if (m_own_graph_chunk)
    {
        m_own_graph_chunk->close();
        m_own_graph_chunk = nullptr;
        FS.r_close(m_own_graph_file);
    }
    m_own_graph_file = nullptr;
}

void CAI_Space::set_alife(CALifeSimulator* alife_simulator)
{
    VERIFY((!m_alife_simulator && alife_simulator) || (m_alife_simulator && !alife_simulator));
    m_alife_simulator = alife_simulator;

    VERIFY(!alife_simulator || !m_game_graph);
    if (alife_simulator)
        return;
    SetGameGraph(nullptr);
}

bool CAI_Space::Unsubscribe(CEventNotifierCallback::CID cid, EEventID event_id)
{
    return m_events_notifier.UnregisterCallback(cid, event_id);
}
