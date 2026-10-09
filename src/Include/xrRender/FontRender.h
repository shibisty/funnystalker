#ifndef FontRender_included
#define FontRender_included
#pragma once

class IGameFont;
struct GameFontData;   // Include/xrEngine/GameFontData.h

class IFontRender
{
public:
    virtual ~IFontRender() {}
    virtual void Initialize(cpcstr cShader, cpcstr cTexture) = 0;
    virtual void OnRender(IGameFont& font, GameFontData& data) = 0;
};

#endif //	FontRender_included
