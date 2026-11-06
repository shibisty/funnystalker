#pragma once

// The IRenderable contract lives in Include/xrEngine/IRenderable.h so the
// renderer can consume it without depending on xrEngine. This header adds the
// engine-side base class only.
#include "Engine/xrEngine/api/engine/IRenderable.h"

// XXX: can't be NOVTABLE because of dynamic_cast in the constructor.. Fix some day
class ENGINE_API /*XR_NOVTABLE*/ RenderableBase : public virtual IRenderable
{
public:
    RenderData renderable;

public:
    RenderableBase();
    virtual ~RenderableBase();
    virtual RenderData& GetRenderData() override final { return renderable; }
    virtual IRender_ObjectSpecific* renderable_ROS() override final;
    virtual bool renderable_ShadowGenerate() override { return false; }
    virtual bool renderable_ShadowReceive() override { return false; }
    bool renderable_Invisible() override { return renderable.invisible; }
    void renderable_Invisible(bool value) override { renderable.invisible = value; }
    bool renderable_HUD() override { return renderable.hud; }
    void renderable_HUD(bool value) override { renderable.hud = value; }
    IGameObject* renderable_GameObject() override { return nullptr; }
};
