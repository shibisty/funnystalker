#pragma once

#include "Core/xrCore/_std_extensions.h"
#include "Core/xrCore/_flags.h"
#include "Core/xrCore/xrstring.h"
#include "Core/xrCore/common/xr_vector.h"

// fwd. decl.
class IReader;
class IWriter;
class CInifile;

// new
#include "Engine/xrEngine/api/engine/GameTypes.h" // EGameIDs, ParseStringToGameType

class PropValue;
class PropItem;
using PropItemVec = xr_vector<PropItem*>;

struct GameTypeChooser
{
    Flags16 m_GameType;
#ifndef MASTER_GOLD
    void FillProp(LPCSTR pref, PropItemVec& items);
#endif

#ifdef _EDITOR
    bool LoadStream(IReader& F);
    bool LoadLTX(CInifile& ini, LPCSTR sect_name, bool bOldFormat);
    void SaveStream(IWriter&);
    void SaveLTX(CInifile& ini, LPCSTR sect_name);
#endif
    void SetDefaults() { m_GameType.one(); }
    bool MatchType(const u16 t) const { return (t == eGameIDNoGame) || !!m_GameType.test(t); };
};
