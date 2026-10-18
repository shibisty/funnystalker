#pragma once

// No xrEngine headers here: the renderer sees the engine only through the
// contracts in Include/ (architecture step 2b.4).
#include "Common/Common.hpp"
#include "xrCore/xrCore.h"
#include "xrCore/_std_extensions.h"
#define ECORE_API
#ifndef NO_XRLOG
#include "xrCore/log.h"
#endif
#include "xrCore/FS.h"
#include "xrCore/FMesh.hpp"
#include "xrCommon/xr_list.h"
#include "xrCore/Threading/TaskManager.hpp" // Task, TaskScheduler
#include "xrCDB/xrXRC.h"
#include "xrCDB/ISpatial.h"
#include "xrCDB/Frustum.h"
#include "xrCDB/xr_collide_defs.h" // collide::ray_cache, rq_*
#include "xrCDB/xr_area.h"         // CObjectSpace (RHost().ObjectSpace())

#include <SDL.h> // window / GL context handles

#include "Include/xrEngine/pure.h"
#include "Include/xrEngine/EngineModules.h"
#include "Include/xrEngine/vis_common.h"
#include "Include/xrEngine/vis_object_data.h"
#include "Include/xrEngine/IRenderable.h"
#include "Include/xrEngine/IPerformanceAlert.hpp"
#include "Include/xrRender/RenderHost.h" // RHost(): the renderer's only door to the engine
#include "Include/xrRender/Render.h"

#include "xrParticles/psystem.h"

#ifdef _DEBUG
#define D3D_DEBUG_INFO
#endif
#include <D3D9.h>

#ifdef XR_RENDER_DG
// net862 (G.3 e): модуль DG без d3d11.h/dxgi/d3dcompiler - D3D11, DXGI, fxc, Tracy D3D11 только в бэкенде (dg_*.cpp).
// Общие типы - d3dcommon.h (D3D_FEATURE_LEVEL, D3D_PRIMITIVE_TOPOLOGY, D3D_SHADER_MACRO, ID3DBlob) и dxgiformat.h
// (на Linux/WASM - DirectX-Headers); описания - свои (Rhi*Desc.h)
#include <d3dcommon.h>
#include <dxgiformat.h>
#else
#include <D3D11.h>
#include <D3DCompiler.h>

#if __has_include(<dxgi1_4.h>)
#include <dxgi1_4.h>
#define HAS_DXGI1_4
#endif

#if __has_include(<d3d11_2.h>)
#include <d3d11_2.h>
#define HAS_DX11_2
#endif

#if __has_include(<d3d11_3.h>)
#include <d3d11_3.h>
#define HAS_DX11_3
#endif

#include <tracy/TracyD3D11.hpp>
#endif // XR_RENDER_DG

#define R_GL 0
#define R_R1 1
#define R_R2 2
#define R_R3 3
#define R_R4 4
#define RENDER R_R4

#include "Layers/xrRenderDX11/CommonTypes.h"

#include "Layers/xrRenderDX11/dx11HW.h"

#include "Layers/xrRender/Shader.h"

#include "Layers/xrRender/R_Backend.h"
#include "Layers/xrRender/R_Backend_Runtime.h"

#include "Layers/xrRender/Blender.h"
#include "Layers/xrRender/Blender_CLSID.h"

#include "Common/_d3d_extensions.h"

#include "Layers/xrRender/ResourceManager.h"
#include "Layers/xrRender/xrRender_console.h"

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
