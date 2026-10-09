#pragma once

// IRenderable: what the renderer needs from any drawable object. Pure
// interface; the engine-side base class (RenderableBase) stays in
// xrEngine/IRenderable.h. (architecture step 2a)

class IRenderVisual;
class IRender_ObjectSpecific;
class IGameObject;

//////////////////////////////////////////////////////////////////////////
// definition ("Renderable")

class RenderData
{
public:
    Fmatrix xform;
    IRenderVisual* visual;
    IRender_ObjectSpecific* pROS;
    bool pROS_Allowed;
    bool invisible; // object should be invisible on the scene graph
    bool hud; // At the current moment, object is being rendered on HUD
    // net451: тело от первого лица - в основном проходе у кусков этого объекта скрыта часть костей (CSkeletonX
    // сводит их в точку); значение - уровень (1 голова и руки, 2 верх корпуса, 3 весь корпус над тазом), 0 - нет;
    // тени - как есть
    u8 first_person_body{};
};

class XR_NOVTABLE IRenderable
{
public:
    virtual ~IRenderable() = 0;
    virtual RenderData& GetRenderData() = 0;
    virtual void renderable_Render(u32 context_id, IRenderable* root) = 0;
    virtual IRender_ObjectSpecific* renderable_ROS() = 0;
    virtual bool renderable_ShadowGenerate() = 0;
    virtual bool renderable_ShadowReceive() = 0;
    virtual bool renderable_Invisible() = 0;
    virtual void renderable_Invisible(bool value) = 0;
    virtual bool renderable_HUD() = 0;
    virtual void renderable_HUD(bool value) = 0;
    // Opaque identity of the owning game object (used by the renderer only as
    // an "ignore" handle for collision queries). nullptr for non-object renderables.
    virtual IGameObject* renderable_GameObject() = 0;
};

inline IRenderable::~IRenderable() = default;
