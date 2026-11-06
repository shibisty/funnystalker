#pragma once

// Escape symbol in font strings: GAME_ACTION_MARK followed by a game action id
// is rendered as the key bound to that action (IRenderHost::ActionBinding).
constexpr char GAME_ACTION_MARK = 27;

#include "Core/xrCore/common/xr_vector.h"
#include "Engine/xrEngine/api/engine/IGameFont.hpp" // EAligment, fs* flags

// Render-facing data of a game font (architecture step 2b.3e). CGameFont
// (engine) derives from IGameFont *and* this; the renderer gets both halves
// through IFontRender::OnRender(IGameFont&, GameFontData&).
struct GameFontData
{
    struct String
    {
        string1024 string;
        float x, y;
        float height;
        u32 c;
        IGameFont::EAligment align;
    };

    Ivector2 vTS;
    u8 uFlags;
    Fvector2 vInterval;
    float fHeight;
    float fXStep;
    float fTCHeight;
    xr_vector<String> strings;
    Fvector* TCMap{};

    const Fvector& GetCharTC(u16 c) const { return TCMap[c]; }
    bool IsMultibyte() const { return (uFlags & IGameFont::fsMultibyte) != 0; }
};
