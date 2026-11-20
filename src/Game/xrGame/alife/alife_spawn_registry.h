////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_spawn_registry.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife spawn registry
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife_spawn_registry_header.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "Game/xrAICore/Navigation/game_graph.h"
#include "Game/xrAICore/Navigation/graph_abstract.h"
#include "server_entity_wrapper.h"
#include "debug/ai/ai_debug.h"

class CServerEntityWrapper;
class CGameGraph;

class CALifeSpawnRegistry : CRandom
{
public:
    typedef CGameGraph::LEVEL_POINT_VECTOR ARTEFACT_SPAWNS;
    typedef CGraphAbstractSerialize<CServerEntityWrapper*, float, ALife::_SPAWN_ID> SPAWN_GRAPH;

public:
    typedef xr_vector<ALife::_SPAWN_ID> SPAWN_IDS;
    typedef AssociativeVector<ALife::_SPAWN_STORY_ID, ALife::_OBJECT_ID> SPAWN_STORY_IDS;

private:
    CALifeSpawnHeader m_header;
    SPAWN_GRAPH m_spawns;
    ARTEFACT_SPAWNS m_artefact_spawn_positions;
    shared_str m_spawn_name;
    SPAWN_IDS m_spawn_roots;
    SPAWN_IDS m_temp0;
    SPAWN_IDS m_temp1;
    SPAWN_STORY_IDS m_spawn_story_ids;

private:
    IReader* m_file;
    IReader* m_chunk;
    CGameGraph* m_game_graph;
    // net1423: граф игры, дополненный уровнями с диска, - копия в памяти (см. world_levels_augment_graph)
    IReader* m_extended_graph = nullptr;
    u8* m_extended_buffer = nullptr;

protected:
    void save_updates(IWriter& stream);
    void load_updates(IReader& stream);
    void build_story_spawns();
    void build_root_spawns();
    void fill_new_spawns_single(SPAWN_GRAPH::CVertex* vertex, xr_vector<ALife::_SPAWN_ID>& spawns,
        ALife::_TIME_ID game_time, xr_vector<ALife::_SPAWN_ID>& objects);
    void fill_new_spawns(SPAWN_GRAPH::CVertex* vertex, xr_vector<ALife::_SPAWN_ID>& spawns, ALife::_TIME_ID game_time,
        xr_vector<ALife::_SPAWN_ID>& objects);
    IC void process_spawns(xr_vector<ALife::_SPAWN_ID>& spawns);
    IC bool redundant(CSE_Abstract& abstract);
    IC bool new_spawn(CSE_Abstract& abstract);
    IC bool enabled_spawn(CSE_Abstract& abstract) const;
    IC bool count_limit(CSE_Abstract& abstract) const;
    IC bool time_limit(CSE_Abstract& abstract, ALife::_TIME_ID game_time) const;
    IC bool spawned_item(CSE_Abstract& abstract, xr_vector<ALife::_SPAWN_ID>& objects) const;
    IC bool spawned_item(SPAWN_GRAPH::CVertex* vertex, xr_vector<ALife::_SPAWN_ID>& objects);
    IC bool object_existance_limit(CSE_Abstract& abstract, xr_vector<ALife::_SPAWN_ID>& objects) const;
    IC bool can_spawn(CSE_Abstract& abstract, ALife::_TIME_ID game_time, xr_vector<ALife::_SPAWN_ID>& objects) const;

public:
    CALifeSpawnRegistry(LPCSTR section);
    virtual ~CALifeSpawnRegistry();
    virtual void load(IReader& file_stream, xrGUID* save_guid = 0);
    virtual void save(IWriter& memory_stream);
    void load(IReader& file_stream, LPCSTR game_name);
    void load(LPCSTR spawn_name);
    void fill_new_spawns(
        xr_vector<ALife::_SPAWN_ID>& spawns, ALife::_TIME_ID game_time, xr_vector<ALife::_SPAWN_ID>& objects);
    IC const CALifeSpawnHeader& header() const;
    IC const SPAWN_GRAPH& spawns() const;
    IC void assign_artefact_position(CSE_ALifeAnomalousZone* anomaly, CSE_ALifeDynamicObject* object) const;
    IC const ALife::_SPAWN_ID& spawn_id(const ALife::_SPAWN_STORY_ID& spawn_story_id) const;
    shared_str const& get_spawn_name() const { return m_spawn_name; }
    IReader* get_spawn_file() const { return m_file; }
};

#include "alife_spawn_registry_inline.h"

// net1423 (doc/world_layers_plan.md, шаг 1): дополнить граф игры уровнями с диска, которых в нём нет.
// Возвращает поток дополненного графа (его память - в buffer, освобождает вызывающий: xr_delete потока,
// xr_free буфера) или nullptr, если добавлять нечего; поток chunk остаётся на прежней позиции.
IReader* world_levels_augment_graph(IReader& chunk, u8*& buffer);
