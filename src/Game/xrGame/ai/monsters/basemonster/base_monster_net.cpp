#include "StdAfx.h"
#include "base_monster.h"
#include "Game/xrAICore/Navigation/ai_object_location.h"
#include "Game/xrAICore/Navigation/game_graph.h"
#include "ai/ai_space.h"
#include "physics/Hit.h"
#include "objects/physics/PHDestroyable.h"
#include "physics/character/CharacterPhysicsSupport.h"
#include "level/Level.h"            // net133: timeServer / net_MinimizeUpdates
#include "ai/movement/movement_manager.h" // net133: movement().m_body

void CBaseMonster::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    m_pPhysics_support->in_NetSave(P);
}

bool CBaseMonster::net_SaveRelevant() { return (inherited::net_SaveRelevant() || BOOL(PPhysicsShell() != NULL)); }
void CBaseMonster::net_Export(NET_Packet& P)
{
    R_ASSERT(Local());

    // net133: свежий кадр позы на каждый экспорт. То же, что уже сделано
    // сталкерам (ai_stalker.cpp:816): NET у локального существа пополняется в
    // shedule_Update, то есть раз в тик планировщика (100-250 мс), а сервер
    // рассылает обновления 30 раз в секунду. Марионетка получала один и тот же
    // кадр с одной меткой времени, net_Import его отбрасывал - и между
    // пригодными кадрами оставалось 100-250 мс при окне интерполяции
    // NET_Latency = 50 мс. Всё остальное время монстр экстраполировался: полз
    // по прямой мимо анимации. Это и есть вторая половина "скользят".
    R_ASSERT(!NET.empty());
    if (!Level().net_MinimizeUpdates() && NET.back().dwTimeStamp < Level().timeServer())
    {
        net_update fresh = NET.back();
        fresh.dwTimeStamp = Level().timeServer();
        fresh.o_model = movement().m_body.current.yaw;
        fresh.o_torso = movement().m_body.current;
        fresh.p_pos = Position();
        fresh.fHealth = GetfHealth();
        NET.push_back(fresh);
    }

    // export last known packet
    net_update& N = NET.back();
    P.w_float(GetfHealth());
    P.w_u32(N.dwTimeStamp);
    // net277: бит 0 - невидим (полтергейст); net298: бит 1 - сбит с ног (лежит в рэгдолле)
    P.w_u8(u8((net_hidden() ? 1 : 0) | (m_pPhysics_support && m_pPhysics_support->knocked() ? 2 : 0)));
    P.w_vec3(N.p_pos);
    P.w_float /*w_angle8*/ (N.o_model);
    P.w_float /*w_angle8*/ (N.o_torso.yaw);
    P.w_float /*w_angle8*/ (N.o_torso.pitch);
    P.w_float /*w_angle8*/ (N.o_torso.roll);
    P.w_u8(u8(g_Team()));
    P.w_u8(u8(g_Squad()));
    P.w_u8(u8(g_Group()));

    GameGraph::_GRAPH_ID l_game_vertex_id = ai_location().game_vertex_id();
    P.w(&l_game_vertex_id, sizeof(l_game_vertex_id));
    P.w(&l_game_vertex_id, sizeof(l_game_vertex_id));
    //	P.w						(&m_fGoingSpeed,			sizeof(m_fGoingSpeed));
    //	P.w						(&m_fGoingSpeed,			sizeof(m_fGoingSpeed));
    float f1 = 0;
    if (ai().game_graph().valid_vertex_id(l_game_vertex_id))
    {
        f1 = Position().distance_to(ai().game_graph().vertex(l_game_vertex_id)->level_point());
        P.w(&f1, sizeof(f1));
        f1 = Position().distance_to(ai().game_graph().vertex(l_game_vertex_id)->level_point());
        P.w(&f1, sizeof(f1));
    }
    else
    {
        P.w(&f1, sizeof(f1));
        P.w(&f1, sizeof(f1));
    }

    // net132: кадр анимации - три слота CControlAnimation (global, legs,
    // torso) готовым MotionID::val плюс скорость глобального слота.
    // Марионетке выбирать нечем: построителя пути и целей у неё нет, и
    // SelectAnimation на клиенте крутится вхолостую - отсюда монстры "едут
    // не по анимациям". Сделано по образцу сталкеров (ai_stalker.cpp:889).
    u32 animations[3];
    u8 sequences[3];
    float animation_speed = -1.f;
    control().animation().get_remote_animations(animations, sequences, animation_speed);
    for (const u32 animation : animations)
        P.w_u32(animation);
    for (const u8 sequence : sequences) // net151: номера запусков слотов
        P.w_u8(sequence);
    P.w_float(animation_speed);
}

void CBaseMonster::net_Import(NET_Packet& P)
{
    R_ASSERT(Remote());
    net_update N;

    u8 flags;

    float health;
    P.r_float(health);
    SetfHealth(health);

    P.r_u32(N.dwTimeStamp);
    P.r_u8(flags);
    P.r_vec3(N.p_pos);
    P.r_float /*r_angle8*/ (N.o_model);
    P.r_float /*r_angle8*/ (N.o_torso.yaw);
    P.r_float /*r_angle8*/ (N.o_torso.pitch);
    P.r_float /*r_angle8*/ (N.o_torso.roll);
    id_Team = P.r_u8();
    id_Squad = P.r_u8();
    id_Group = P.r_u8();

    GameGraph::_GRAPH_ID l_game_vertex_id = ai_location().game_vertex_id();
    P.r(&l_game_vertex_id, sizeof(l_game_vertex_id));
    P.r(&l_game_vertex_id, sizeof(l_game_vertex_id));

    if (NET.empty() || (NET.back().dwTimeStamp < N.dwTimeStamp))
    {
        NET.push_back(N);
        NET_WasInterpolating = TRUE;
    }

    //	P.r						(&m_fGoingSpeed,			sizeof(m_fGoingSpeed));
    //	P.r						(&m_fGoingSpeed,			sizeof(m_fGoingSpeed));
    float f1 = 0;
    if (ai().game_graph().valid_vertex_id(l_game_vertex_id))
    {
        f1 = Position().distance_to(ai().game_graph().vertex(l_game_vertex_id)->level_point());
        P.r(&f1, sizeof(f1));
        f1 = Position().distance_to(ai().game_graph().vertex(l_game_vertex_id)->level_point());
        P.r(&f1, sizeof(f1));
    }
    else
    {
        P.r(&f1, sizeof(f1));
        P.r(&f1, sizeof(f1));
    }

    // net132: кадр анимации с хоста (см. net_Export).
    u32 animations[3];
    for (u32& animation : animations)
        P.r_u32(animation);
    u8 sequences[3];
    for (u8& sequence : sequences)
        P.r_u8(sequence);
    float animation_speed = -1.f;
    P.r_float(animation_speed);
    control().animation().set_remote_animations(animations, sequences, animation_speed);

    // net277: раньше - всегда setVisible(TRUE): невидимый полтергейст на клиенте был виден
    net_remote_hidden((flags & 1) != 0);
    if (m_pPhysics_support && g_Alive()) // net298
        m_pPhysics_support->knock_remote((flags & 2) != 0);
    setEnabled(TRUE);
}
