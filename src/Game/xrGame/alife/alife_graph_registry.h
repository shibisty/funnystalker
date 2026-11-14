////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_graph_registry.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife graph registry
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "xrServer_Objects_ALife_All.h"
#include "alife_level_registry.h"

class CSE_ALifeCreatureActor;
class CSE_ALifeInventoryItem;

class XRGAMEPLAY_API CALifeGraphRegistry
{
public:
    typedef CSafeMapIterator<ALife::_OBJECT_ID, CSE_ALifeDynamicObject, std::less<ALife::_OBJECT_ID>, false>
        OBJECT_REGISTRY;

public:
    class CGraphPointInfo
    {
    protected:
        OBJECT_REGISTRY m_objects;

    public:
        IC OBJECT_REGISTRY& objects() { return (m_objects); }
        IC const OBJECT_REGISTRY& objects() const { return (m_objects); }
    };

public:
    typedef xr_vector<CGraphPointInfo> GRAPH_REGISTRY;
    typedef xr_vector<GameGraph::_GRAPH_ID> TERRAIN_REGISTRY;

protected:
    GRAPH_REGISTRY m_objects;
    TERRAIN_REGISTRY m_terrain[GameGraph::LOCATION_TYPE_COUNT][GameGraph::LOCATION_COUNT];
    CALifeLevelRegistry* m_level;
    CSE_ALifeCreatureActor* m_actor;
    // net114: якоря - точки, вокруг которых мир обязан быть online. Актёр
    // симулятора здесь НЕ лежит, он учитывается отдельно; сюда попадают
    // остальные игроки, которых симулятор своими не считает.
    xr_vector<Fvector> m_anchors;
    float m_process_time;
    xr_vector<CSE_ALifeDynamicObject*> m_temp;

protected:
    void setup_current_level();
    template <typename F, typename C>
    IC void iterate(C& c, const F& f);

public:
    CALifeGraphRegistry();
    virtual ~CALifeGraphRegistry();
    void on_load();
    void update(CSE_ALifeDynamicObject* object);
    void attach(CSE_Abstract& object, CSE_ALifeInventoryItem* item, GameGraph::_GRAPH_ID game_vertex_id,
        bool alife_query = true, bool add_children = true);
    void detach(CSE_Abstract& object, CSE_ALifeInventoryItem* item, GameGraph::_GRAPH_ID game_vertex_id,
        bool alife_query = true, bool remove_children = true);
    IC void assign(CSE_ALifeMonsterAbstract* object);
    void add(CSE_ALifeDynamicObject* object, GameGraph::_GRAPH_ID game_vertex_id, bool bUpdateSwitchObjects = true);
    void remove(CSE_ALifeDynamicObject* object, GameGraph::_GRAPH_ID game_vertex_id, bool bUpdateSwitchObjects = true);
    IC void change(
        CSE_ALifeDynamicObject* object, GameGraph::_GRAPH_ID game_vertex_id, GameGraph::_GRAPH_ID next_game_vertex_id);
    IC CALifeLevelRegistry& level() const;
    IC void set_process_time(const float& process_time);
    IC CSE_ALifeCreatureActor* actor() const;
    // net114: список якорей пересобирается раз за проход переключения, на
    // главном потоке. anchor_distance - то, чем следует мерить "далеко ли":
    // минимум по актёру симулятора и всем якорям.
    void anchors_clear();
    void anchor_add(const Fvector& position);
    float anchor_distance(const Fvector& position) const;
    IC u32 anchor_count() const { return u32(m_anchors.size()); }
    IC const xr_vector<Fvector>& anchors() const { return m_anchors; }
    IC const GRAPH_REGISTRY& objects() const;
    template <typename F>
    IC void iterate_objects(GameGraph::_GRAPH_ID game_vertex_id, const F& f);
};

#include "alife_graph_registry_inline.h"
