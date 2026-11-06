#include "stdafx.h"
#include "dxRenderFactory.h"
#include "RenderHolderCounters.h"

#include "dxStatGraphRender.h"
#ifndef _EDITOR
#include "dxLensFlareRender.h"
#include "dxImGuiRender.h"
#endif
#ifndef _EDITOR
#include "dxThunderboltRender.h"
#include "dxThunderboltDescRender.h"
#include "dxRainRender.h"
#include "dxLensFlareRender.h"
#include "dxEnvironmentRender.h"
#include "dxObjectSpaceRender.h"
#endif // _EDITOR

#include "dxFontRender.h"
#include "dxImGuiRender.h" // net965: dxRmlRender
#include "dxWallMarkArray.h"
#include "dxUISequenceVideoItem.h"
#include "dxUIShader.h"

namespace xray::render::RENDER_NAMESPACE
{
dxRenderFactory RenderFactoryImpl;

// Kind - семейство из RenderHolderCounters.h: счётчик остатка ведётся прямо в
// фабрике, других путей выдачи у этих объектов нет.
#define RENDER_FACTORY_IMPLEMENT_AS(Class, Kind)\
    I##Class* dxRenderFactory::Create##Class()\
    { xray::render::note_render_holder(xray::render::Kind, +1); return xr_new<dx##Class>(); }\
    void dxRenderFactory::Destroy##Class(I##Class* pObject)\
    {\
        if (pObject)\
            xray::render::note_render_holder(xray::render::Kind, -1);\
        xr_delete((dx##Class*&)pObject);\
    }

#ifndef _EDITOR
RENDER_FACTORY_IMPLEMENT_AS(UISequenceVideoItem, rhk_ui_video)
RENDER_FACTORY_IMPLEMENT_AS(UIShader, rhk_ui_shader)
RENDER_FACTORY_IMPLEMENT_AS(StatGraphRender, rhk_stat_graph)
#ifdef DEBUG
RENDER_FACTORY_IMPLEMENT_AS(ObjectSpaceRender, rhk_object_space)
#endif // DEBUG
RENDER_FACTORY_IMPLEMENT_AS(WallMarkArray, rhk_wallmark_array)
#endif // _EDITOR

#ifndef _EDITOR
RENDER_FACTORY_IMPLEMENT_AS(ThunderboltRender, rhk_thunderbolt)
RENDER_FACTORY_IMPLEMENT_AS(ThunderboltDescRender, rhk_thunderbolt_desc)
RENDER_FACTORY_IMPLEMENT_AS(RainRender, rhk_rain)
RENDER_FACTORY_IMPLEMENT_AS(LensFlareRender, rhk_lens_flare)
RENDER_FACTORY_IMPLEMENT_AS(ImGuiRender, rhk_imgui)
RENDER_FACTORY_IMPLEMENT_AS(EnvironmentRender, rhk_environment)
RENDER_FACTORY_IMPLEMENT_AS(EnvDescriptorRender, rhk_env_descriptor)
RENDER_FACTORY_IMPLEMENT_AS(FlareRender, rhk_flare)
#endif
RENDER_FACTORY_IMPLEMENT_AS(FontRender, rhk_font)
RENDER_FACTORY_IMPLEMENT_AS(RmlRender, rhk_rml) // net965 (U2): класс - в dxImGuiRender.h
} // namespace xray::render::RENDER_NAMESPACE
