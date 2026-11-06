#include "StdAfx.h"
#include "player.h"

namespace
{
CEntityAlive* g_player{};
IPlayer* g_player_if{};
} // namespace

CEntityAlive* Player() { return g_player; }
IPlayer* PlayerIf() { return g_player_if; }
// net1211/1212: только dynamic_cast - CLSID актёра бывает не CLSID_OBJECT_ACTOR (вылет player_hud.cpp:513)
IPlayer* AsPlayer(IGameObject* o) { return o ? dynamic_cast<IPlayer*>(o) : nullptr; }
void PlayerSet(CEntityAlive* entity, IPlayer* iface)
{
    g_player = entity;
    g_player_if = iface;
}
