#pragma once

#pragma warning(disable:4995)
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

#pragma warning(default:4995)
#pragma warning(disable:4714)
#pragma warning( 4 : 4018 )
#pragma warning( 4 : 4244 )
#pragma warning(disable:4237)

#include "xrParticles/psystem.h"

#include "glad/gl.h"
#include <SDL_opengl.h>
#include <SDL_opengl_glext.h>

#define R_GL 0
#define R_R1 1
#define R_R2 2
#define R_R3 3
#define R_R4 4
#define RENDER R_GL

#include "Layers/xrRenderGL/CommonTypes.h"

#include "Layers/xrRenderGL/glHW.h"
#include "Layers/xrRender/Debug/dxPixEventWrapper.h"

#include "Layers/xrRender/Shader.h"

#include "Layers/xrRender/R_Backend.h"
#include "Layers/xrRender/R_Backend_Runtime.h"

#include "Layers/xrRender/Blender.h"
#include "Layers/xrRender/Blender_CLSID.h"

#include "Common/_d3d_extensions.h"

#include "Layers/xrRender/ResourceManager.h"
#include "Layers/xrRender/xrRender_console.h"

#include "r2.h"
#include "gl_rendertarget.h"

namespace xray::render::RENDER_NAMESPACE
{
IC void jitter(CBlender_Compile& C)
{
    C.r_Sampler("jitter0", JITTER(0), true, D3DTADDRESS_WRAP, D3DTEXF_POINT, D3DTEXF_NONE, D3DTEXF_POINT);
    C.r_Sampler("jitter1", JITTER(1), true, D3DTADDRESS_WRAP, D3DTEXF_POINT, D3DTEXF_NONE, D3DTEXF_POINT);
    C.r_Sampler("jitter2", JITTER(2), true, D3DTADDRESS_WRAP, D3DTEXF_POINT, D3DTEXF_NONE, D3DTEXF_POINT);
    C.r_Sampler("jitter3", JITTER(3), true, D3DTADDRESS_WRAP, D3DTEXF_POINT, D3DTEXF_NONE, D3DTEXF_POINT);
}
} // namespace xray::render::RENDER_NAMESPACE
