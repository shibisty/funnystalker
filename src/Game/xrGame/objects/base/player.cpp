#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "player.h"
#include "actor/Actor_Flags.h" // net1246: флаги игрока (механизм)
#include "actor/actor_defs.h" // net1246: mc* - состояние движения
#include "Engine/xrEngine/api/engine/GameTypes.h" // net1246: eGameIDSingle
class CActor;

namespace
{
CEntityAlive* g_player{};
IPlayer* g_player_if{};
} // namespace

XRGAMEPLAY_API CEntityAlive* Player() { return g_player; }
IPlayer* PlayerIf() { return g_player_if; }
// net1211/1212: только dynamic_cast - CLSID актёра бывает не CLSID_OBJECT_ACTOR (вылет player_hud.cpp:513)
XRGAMEPLAY_API IPlayer* AsPlayer(IGameObject* o) { return o ? dynamic_cast<IPlayer*>(o) : nullptr; }
XRGAMEPLAY_API void PlayerSet(CEntityAlive* entity, IPlayer* iface)
{
    g_player = entity;
    g_player_if = iface;
}

// net1244 (G1b.8): точка старта игрока (её задают A-Life и скрипты, читает актёр) и счётчики сетевых импортов актёра
// (диагностика сталкера-марионетки) - механизм «игрок»; раньше определялись в actor/Actor_Network.cpp (домен)
int g_start_game_vertex_id = 0;
Fvector g_start_position{};
XRGAMEPLAY_DATA u32 g_actor_imports = 0;
XRGAMEPLAY_DATA u32 g_actor_interp_frames = 0;
XRGAMEPLAY_DATA u32 g_actor_snap_frames = 0;

// net1246 (G1b.11): флаги игрока (их читают баллистика и ввод уровня) - из actor/Actor.cpp
XRGAMEPLAY_DATA Flags32 psActorFlags =
{
    AF_GODMODE_RT |
    AF_AUTOPICKUP |
    AF_RUN_BACKWARD |
    AF_IMPORTANT_SAVE |
    AF_MULTI_ITEM_PICKUP |
    AF_USE_TRACERS
    // net451: AF_FIRST_PERSON_BODY (g_actor_body) - выключено по умолчанию: срез у пояса виден при повороте камеры
};

// net1246: ускорение игрока по состоянию движения (эффектор качания камеры - механизм) - из actor/Actor_Movement.cpp
XRGAMEPLAY_API bool isActorAccelerated(u32 mstate, bool ZoomMode)
{
    bool res = false;
    if (mstate & mcAccel)
        res = false;
    else
        res = true;

    if (mstate & (mcCrouch | mcClimb | mcJump | mcLanding | mcLanding2))
        return res;
    if (mstate & mcLookout || ZoomMode)
        return false;
    return res;
}

// net1246: глобальный актёр одиночной игры и доступ к нему - из actor/Actor_Network.cpp
XRGAMEPLAY_DATA CActor* g_actor = NULL;
u32 GameID();
XRGAMEPLAY_API CActor* Actor()
{
    R_ASSERT2(GameID() == eGameIDSingle, "Actor() method invokation must be only in Single Player game!");
    VERIFY(g_actor);
    return (g_actor);
};
