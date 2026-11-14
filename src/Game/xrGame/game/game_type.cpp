#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "game_type.h"
#include "level/Level.h"

XRGAMEPLAY_API bool OnServer() noexcept
{
    return g_pGameLevel != nullptr ? Level().IsServer() : false;
}

XRGAMEPLAY_API bool OnClient() noexcept
{
    return g_pGameLevel != nullptr ? Level().IsClient() : false;
}

XRGAMEPLAY_API bool IsGameTypeSingle() noexcept
{
    return g_pGamePersistent->GameType() == eGameIDSingle;
}

XRGAMEPLAY_DATA ESingleGameDifficulty g_SingleGameDifficulty = egdStalker; // net1242: из game_cl_single.cpp (домен)

// net1246 (G1b.11): имя режима (его зовут сервер и состояние режима) - из level/GamePersistent.cpp
XRGAMEPLAY_API LPCSTR GameTypeToString(EGameIDs gt, bool bShort)
{
    switch (gt)
    {
    case eGameIDSingle:             return "single";
    case eGameIDDeathmatch:         return (bShort) ? "dm"  : "deathmatch";
    case eGameIDTeamDeathmatch:     return (bShort) ? "tdm" : "teamdeathmatch";
    case eGameIDArtefactHunt:       return (bShort) ? "ah"  : "artefacthunt";
    case eGameIDCaptureTheArtefact: return (bShort) ? "cta" : "capturetheartefact";
    case eGameIDDominationZone:     return (bShort) ? "dz"  : "dominationzone";
    case eGameIDTeamDominationZone: return (bShort) ? "tdz" : "teamdominationzone";
    default: return "---";
    }
}

// net1246: главное меню движка (эффектор Ansel) - из ui/MainMenu.cpp; только приведение указателя
class CMainMenu;
XRGAMEPLAY_API CMainMenu* MainMenu() { return (CMainMenu*)g_pGamePersistent->m_pMainMenu; }
