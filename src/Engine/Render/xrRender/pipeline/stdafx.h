#pragma once

// No xrEngine headers here: the renderer sees the engine only through the
// contracts in Include/ (architecture step 2b.4).
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/_std_extensions.h"
#define ECORE_API
#ifndef NO_XRLOG
#include "Core/xrCore/log.h"
#endif
#include "Core/xrCore/FS.h"
#include "Core/xrCore/FMesh.hpp"
#include "Core/xrCore/common/xr_list.h"
#include "Core/xrCore/Threading/TaskManager.hpp" // Task, TaskScheduler
#include "Engine/xrEngine/xrXRC.h"
#include "Core/xrCore/cdb/ISpatial.h"
#include "Core/xrCore/cdb/Frustum.h"
#include "Core/xrCore/cdb/xr_collide_defs.h" // collide::ray_cache, rq_*
#include "Engine/xrEngine/xr_area.h"         // CObjectSpace (RHost().ObjectSpace())

#include <SDL.h> // window / GL context handles

#include "Engine/xrEngine/api/engine/pure.h"
#include "Engine/xrEngine/api/engine/EngineModules.h"
#include "Engine/xrEngine/api/engine/vis_common.h"
#include "Engine/xrEngine/api/engine/vis_object_data.h"
#include "Engine/xrEngine/api/engine/IRenderable.h"
#include "Engine/xrEngine/api/engine/IPerformanceAlert.hpp"
#include "Engine/xrEngine/api/render/RenderHost.h" // RHost(): the renderer's only door to the engine
#include "Engine/xrEngine/api/render/Render.h"

#include "Engine/xrEngine/particles/psystem.h"

#ifdef _DEBUG
#define D3D_DEBUG_INFO
#endif
#include <D3D9.h>

// net862 (G.3 e): модуль DG без d3d11.h/dxgi/d3dcompiler - D3D11, DXGI, fxc, Tracy D3D11 только в бэкенде (dg_*.cpp).
// Общие типы - d3dcommon.h (D3D_FEATURE_LEVEL, D3D_PRIMITIVE_TOPOLOGY, D3D_SHADER_MACRO, ID3DBlob) и dxgiformat.h
// (на Linux/WASM - DirectX-Headers); описания - свои (Rhi*Desc.h)
#include <d3dcommon.h>
#include <dxgiformat.h>

#define R_GL 0
#define R_R1 1
#define R_R2 2
#define R_R3 3
#define R_R4 4
#define RENDER R_R4

#include "Engine/Render/xrRender/rhi/CommonTypes.h"

#include "Engine/Render/xrRender/rhi/dx11HW.h"

#include "Engine/Render/xrRender/Shader.h"

#include "Engine/Render/xrRender/R_Backend.h"
#include "Engine/Render/xrRender/R_Backend_Runtime.h"

#include "Engine/Render/xrRender/Blender.h"
#include "Engine/Render/xrRender/Blender_CLSID.h"

#include "Core/xrCore/common/_d3d_extensions.h"

#include "Engine/Render/xrRender/ResourceManager.h"
#include "Engine/Render/xrRender/xrRender_console.h"

#include "r2.h"
#include "r4_rendertarget.h"

namespace xray::render::RENDER_NAMESPACE
{
IC void jitter(CBlender_Compile& C)
{
    //	C.r_Sampler	("jitter0",	JITTER(0), true, D3DTADDRESS_WRAP, D3DTEXF_POINT, D3DTEXF_NONE, D3DTEXF_POINT);
    //	C.r_Sampler	("jitter1",	JITTER(1), true, D3DTADDRESS_WRAP, D3DTEXF_POINT, D3DTEXF_NONE, D3DTEXF_POINT);
    //	C.r_Sampler	("jitter2",	JITTER(2), true, D3DTADDRESS_WRAP, D3DTEXF_POINT, D3DTEXF_NONE, D3DTEXF_POINT);
    //	C.r_Sampler	("jitter3",	JITTER(3), true, D3DTADDRESS_WRAP, D3DTEXF_POINT, D3DTEXF_NONE, D3DTEXF_POINT);
    C.r_dx11Texture("jitter0", JITTER(0));
    C.r_dx11Texture("jitter1", JITTER(1));
    C.r_dx11Texture("jitter2", JITTER(2));
    C.r_dx11Texture("jitter3", JITTER(3));
    C.r_dx11Texture("jitter4", JITTER(4));
    C.r_dx11Texture("jitterMipped", r2_jitter_mipped);
    C.r_dx11Sampler("smp_jitter");
}
} // namespace xray::render::RENDER_NAMESPACE
