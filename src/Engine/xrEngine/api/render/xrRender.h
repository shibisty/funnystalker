#pragma once

#include "Engine/xrEngine/api/engine/EngineModules.h"

#ifdef XRAY_STATIC_BUILD
#    define XRRENDER_R4_API
#    define XRRENDER_GL_API
#    define XRRENDER_NULL_API
#    define XRRENDER_DG_API
#    define XRRENDER_NG_API
#else
#    ifdef XRRENDER_R4_EXPORTS
#        define XRRENDER_R4_API XR_EXPORT
#    else
#        define XRRENDER_R4_API XR_IMPORT
#    endif
#    ifdef XRRENDER_GL_EXPORTS
#        define XRRENDER_GL_API XR_EXPORT
#    else
#        define XRRENDER_GL_API XR_IMPORT
#    endif
#    ifdef XRRENDER_NULL_EXPORTS
#        define XRRENDER_NULL_API XR_EXPORT
#    else
#        define XRRENDER_NULL_API XR_IMPORT
#    endif
#    ifdef XRRENDER_DG_EXPORTS
#        define XRRENDER_DG_API XR_EXPORT
#    else
#        define XRRENDER_DG_API XR_IMPORT
#    endif
#    ifdef XRRENDER_NG_EXPORTS // net1372 (NG0)
#        define XRRENDER_NG_API XR_EXPORT
#    else
#        define XRRENDER_NG_API XR_IMPORT
#    endif
#endif

namespace xray::render
{
#ifdef XR_PLATFORM_WINDOWS
namespace render_r4
{
XRRENDER_R4_API RendererModule* GetRendererModule();
}
namespace render_dg // net418 (B4): новый рендер DG, фаза 1 - R4 под своим именем
{
XRRENDER_DG_API RendererModule* GetRendererModule();
}
namespace render_ng // net1372 (NG0, doc/ng_plan.md): рендер нового поколения, пока DG под своим именем
{
XRRENDER_NG_API RendererModule* GetRendererModule();
}
#endif
namespace render_gl
{
XRRENDER_GL_API RendererModule* GetRendererModule();
}
namespace render_null // net359 (B2.5): без устройства - для сервера (-rnull)
{
XRRENDER_NULL_API RendererModule* GetRendererModule();
}
} // namespace xray::render
