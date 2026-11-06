#pragma once

// Game type ids and the command-line parser (architecture step 2c). The
// engine (IGame_Persistent) only needs these; GameTypeChooser - the editor
// facing property holder - stays in xrServerEntities/gametype_chooser.h.

#include "Core/xrCore/_std_extensions.h"

enum EGameIDs
{
    eGameIDNoGame = u32(0),
    eGameIDSingle = u32(1) << 0,
    eGameIDDeathmatch = u32(1) << 1,
    eGameIDTeamDeathmatch = u32(1) << 2,
    eGameIDArtefactHunt = u32(1) << 3,
    eGameIDCaptureTheArtefact = u32(1) << 4,
    eGameIDDominationZone = u32(1) << 5,
    eGameIDTeamDominationZone = u32(1) << 6,
};

// This enum should "extend" EGameIDs with the values which are defined in SoC.
// It's necessary for correct displaying game types in the unified master-list
enum EGameIDs_ext
{
    eGameIDTeamDeathmatch_SoC = u32(6),
    eGameIDArtefactHunt_SoC = u32(7),
};

inline EGameIDs ParseStringToGameType(pcstr str)
{
    const auto IS = [str](pcstr name)
    {
        return !xr_strcmp(str, name);
    };

    if (IS("single"))                          return eGameIDSingle;
    if (IS("deathmatch") || IS("dm"))          return eGameIDDeathmatch;
    if (IS("teamdeathmatch") || IS("tdm"))     return eGameIDTeamDeathmatch;
    if (IS("artefacthunt") || IS("ah"))        return eGameIDArtefactHunt;
    if (IS("capturetheartefact") || IS("cta")) return eGameIDCaptureTheArtefact;
    if (IS("dominationzone"))                  return eGameIDDominationZone;
    if (IS("teamdominationzone"))              return eGameIDTeamDominationZone;
    return eGameIDNoGame; //EGameIDs
}
