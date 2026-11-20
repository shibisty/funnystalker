#pragma once

// net1435 (пакет 13): заглушка «пространства ИИ» для тестов xrAICore.
// Часть кода xrAICore берёт графы и решатель не из аргументов, а из глобального GEnv.AISpace: планировщик
// (CProblemSolver::solve) - решатель, точка патрульного пути (CPatrolPoint::level_vertex_id без аргументов) - графы.
// В игре пространство создаёт xrGame; здесь - наследник базового класса, которому графы дают снаружи.
// Подключается после AISpaceBase.hpp и graph_engine.h.

namespace ai_test
{
struct ai_space_stub : AISpaceBase // конструктор базового класса сам записывает себя в GEnv.AISpace
{
    explicit ai_space_stub(CGameGraph* game = nullptr, CLevelGraph* level = nullptr)
    {
        m_game_graph = game;
        m_level_graph = level;
        m_level_has_ai = level != nullptr;
        m_graph_engine = xr_new<CGraphEngine>(1024); // удалит деструктор базового класса
    }

    ~ai_space_stub() override
    {
        m_game_graph = nullptr; // графы принадлежат тесту
        m_level_graph = nullptr;
    }
};
} // namespace ai_test
