#pragma once

#include "Engine/xrEngine/Engine.h"      // ENGINE_API

// ---------------------------------------------------------------------------
// IRenderResettable
//
// Implemented by any engine/game subsystem that holds objects obtained from
// the *current* renderer implementation (objects minted by IRenderFactory,
// scene visuals, raw GPU handles) and therefore cannot survive a renderer
// swap on its own.
//
// It generalises the existing seqDeviceReset mechanism: seqDeviceReset assumes
// the renderer identity is unchanged (swap-chain / resolution reset), whereas
// a renderer swap tears the whole renderer down and brings a *different* one
// up. Holders release everything in OnRendererDetach() and re-create it in
// OnRendererAttach() (by which point GEnv is already re-pointed to the new
// renderer).
//
// Register on construction, unregister on destruction. The switch transaction
// walks the registry in registration order for Detach and in reverse for
// Attach, so a holder created after its dependency is torn down first and
// rebuilt last.
// ---------------------------------------------------------------------------
class ENGINE_API IRenderResettable
{
public:
    virtual ~IRenderResettable() = default;

    // Release everything obtained from the current (old) renderer.
    // Called before the old renderer is destroyed; GEnv still points at it.
    virtual void OnRendererDetach() = 0;

    // Re-create everything against the new renderer.
    // Called after the new renderer is up; GEnv points at the new one.
    virtual void OnRendererAttach() = 0;
};

// Registry management (safe to call before/after a swap; ignores duplicates).
ENGINE_API void RenderReset_Register(IRenderResettable* holder);
ENGINE_API void RenderReset_Unregister(IRenderResettable* holder);

// Driven by the renderer-switch transaction (see CEngineAPI::SwitchRenderer).
ENGINE_API void RenderReset_DetachAll(); // forward order
ENGINE_API void RenderReset_AttachAll(); // reverse order
