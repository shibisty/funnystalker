#pragma once

// What the renderer needs from the HUD (architecture step 2b.3c). The engine's
// CCustomHUD implements it; the renderer never sees the engine class.
class XR_NOVTABLE IHUDRenderable
{
public:
    virtual ~IHUDRenderable() = default;
    virtual void Render_First(u32 context_id) = 0;
    virtual void Render_Last(u32 context_id) = 0;
    virtual bool RenderActiveItemUIQuery() = 0;
    virtual void RenderActiveItemUI() = 0;
};
