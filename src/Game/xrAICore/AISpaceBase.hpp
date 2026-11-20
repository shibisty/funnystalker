#pragma once

#include "Core/xrCore/xrCore.h"

#ifdef XRAY_STATIC_BUILD
#   define XRAICORE_API
#else
#   ifdef XRAICORE_EXPORTS
#      define XRAICORE_API XR_EXPORT
#   else
#      define XRAICORE_API XR_IMPORT
#   endif
#endif

class CGameGraph;
class CGameLevelCrossTable;
class CLevelGraph;
class CGraphEngine;
class CPatrolPathStorage;

class XRAICORE_API AISpaceBase
{
protected:
    CGameGraph* m_game_graph = nullptr; // not owned by AISpaceBase
    CLevelGraph* m_level_graph = nullptr;
    bool m_level_has_ai = false; // net1425: у загруженного уровня есть ячейки ИИ-сетки (см. get_level_graph)
    CGraphEngine* m_graph_engine = nullptr;
    CPatrolPathStorage* m_patrol_path_storage = nullptr;

protected:
    AISpaceBase();
    void Load(const char* levelName);
    void Unload(bool reload);
    void Initialize();
    void Validate(u32 levelId) const;
    // net84: сверка геймдаты со всеми уровнями графа - зовётся из SetGameGraph,
    // то есть один раз при загрузке графа, до первого перехода.
    void ValidateGameData() const;
    void patrol_path_storage_raw(IReader& stream);
    void patrol_path_storage(IReader& stream);
    void SetGameGraph(CGameGraph* gameGraph);

public:
    virtual ~AISpaceBase();
    inline CGameGraph& game_graph() const;
    inline CGameGraph* get_game_graph() const;
    inline CLevelGraph& level_graph() const;
    inline const CLevelGraph* get_level_graph() const;
    const CGameLevelCrossTable& cross_table() const;
    const CGameLevelCrossTable* get_cross_table() const;
    inline const CPatrolPathStorage& patrol_paths() const;
    inline CGraphEngine& graph_engine() const;
};

inline CGameGraph& AISpaceBase::game_graph() const
{
    VERIFY(m_game_graph);
    return *m_game_graph;
}

inline CGameGraph* AISpaceBase::get_game_graph() const { return m_game_graph; }
inline CLevelGraph& AISpaceBase::level_graph() const
{
    VERIFY(m_level_graph);
    return *m_level_graph;
}

// net1425: «есть ли ИИ-сетка». На уровне без ИИ (пустая сетка, doc/world_layers_plan.md) ответ - нет: весь код,
// написанный под сетевую игру, уже спрашивает именно так и обходит привязку объектов к ячейкам. Сама пустая сетка
// доступна через level_graph() - у неё спрашивают номер загруженного уровня.
inline const CLevelGraph* AISpaceBase::get_level_graph() const { return m_level_has_ai ? m_level_graph : nullptr; }
inline CGraphEngine& AISpaceBase::graph_engine() const
{
    VERIFY(m_graph_engine);
    return *m_graph_engine;
}

inline const CPatrolPathStorage& AISpaceBase::patrol_paths() const
{
    VERIFY(m_patrol_path_storage);
    return *m_patrol_path_storage;
}
