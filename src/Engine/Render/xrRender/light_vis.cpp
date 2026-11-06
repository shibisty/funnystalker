#include "stdafx.h"
#include "Engine/Render/xrRender/light.h"
#include "Core/xrCore/cdb/Intersect.hpp"

namespace xray::render::RENDER_NAMESPACE
{
const u32 delay_small_min = 1;
const u32 delay_small_max = 3;
const u32 delay_large_min = 10;
const u32 delay_large_max = 20;
const u32 cullfragments = 4;

void light::vis_prepare(CBackend& cmd_list)
{
    if (int(indirect_photons) != ps_r2_GI_photons)
        gi_generate();

    //	. test is sheduled for future	= keep old result
    //	. test time comes :)
    //		. camera inside light volume	= visible,	shedule for 'small' interval
    //		. perform testing				= ???,		pending

    u32 frame = RHost().Frame().dwFrame;
    if (frame < vis.frame2test)
        return;

    // net900: запрос прошлых кадров ещё в пути (результат читается без ожидания) - ждём его, состояние прежнее.
    // Застрявший дольше 8 кадров - отменяем и выдаём заново
    if (vis.pending && ps_r2_occq_async && frame - vis.query_frame < 8)
        return;

    // A query still pending here belongs to an earlier frame whose vis_update()
    // never ran (the light left the package, or the frame was cut short).
    // frame2test is only advanced by vis_update(), so we get here every frame
    // and would otherwise overwrite query_id, leaking the query object.
    vis_cancel();

    float safe_area = VIEWPORT_NEAR;
    {
        float a0 = deg2rad(RHost().View().fFOV * RHost().View().fASPECT / 2.f);
        float a1 = deg2rad(RHost().View().fFOV / 2.f);
        float x0 = VIEWPORT_NEAR / _cos(a0);
        float x1 = VIEWPORT_NEAR / _cos(a1);
        float c = _sqrt(x0 * x0 + x1 * x1);
        safe_area = _max(_max(VIEWPORT_NEAR, _max(x0, x1)), c);
    }

    // Msg	("sc[%f,%f,%f]/c[%f,%f,%f] - sr[%f]/r[%f]",VPUSH(spatial.center),VPUSH(position),spatial.radius,range);
    // Msg	("dist:%f, sa:%f",RHost().View().vCameraPosition.distance_to(spatial.center),safe_area);
    bool skiptest = false;
    if (ps_r2_ls_flags.test(R2FLAG_EXP_DONT_TEST_UNSHADOWED) && !flags.bShadow)
        skiptest = true;
    if (ps_r2_ls_flags.test(R2FLAG_EXP_DONT_TEST_SHADOWED) && flags.bShadow)
        skiptest = true;

    if (skiptest || RHost().View().vCameraPosition.distance_to(spatial.sphere.P) <= (spatial.sphere.R * 1.01f + safe_area))
    { // small error
        vis.visible = true;
        vis.pending = false;
        vis.frame2test = frame + ::Random.randI(delay_small_min, delay_small_max);
        return;
    }

    // testing
    vis.pending = true;
    vis.query_frame = frame; // net900
    xform_calc();
    cmd_list.set_xform_world(m_xform);
    vis.query_order = RImplementation.occq_begin(vis.query_id);
    //	Hack: Igor. Light is visible if it's frutum is visible. (Only for volumetric)
    //	Hope it won't slow down too much since there's not too much volumetric lights
    //	TODO: sort for performance improvement if this technique hurts
    if ((flags.type == IRender_Light::SPOT) && flags.bShadow && flags.bVolumetric)
        cmd_list.set_Stencil(FALSE);
    else
        cmd_list.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00);
    RImplementation.Target->draw_volume(cmd_list, this);
    RImplementation.occq_end(vis.query_id);
}

void light::vis_cancel()
{
    if (!vis.pending)
        return;
    RImplementation.occq_cancel(vis.query_id);
    vis.pending = false;
}

void light::vis_update()
{
    //	. not pending	->>> return (early out)
    //	. test-result:	visible:
    //		. shedule for 'large' interval
    //	. test-result:	invisible:
    //		. shedule for 'next-frame' interval

    if (!vis.pending)
        return;

    const u32 frame = RHost().Frame().dwFrame;
    // net900: rp_lights ЦП 4-12 мс - ожидание запросов, выданных в этом же кадре (rp_light_vis): на D3D12 результат
    // есть только после исполнения списка - ЦП ждал GPU. Теперь без ожидания: не готов - остаётся прежнее
    // «видим/не видим», запрос дочитаем в следующем кадре (задержка появления источника - 1-2 кадра)
    R_occlusion::occq_result fragments = 0;
    if (ps_r2_occq_async)
    {
        if (!RImplementation.occq_try(vis.query_id, fragments))
            return;
    }
    else
        fragments = RImplementation.occq_get(vis.query_id);
    // Log					("",fragments);
    vis.visible = (fragments > cullfragments);
    vis.pending = false;
    if (vis.visible)
    {
        vis.frame2test = frame + ::Random.randI(delay_large_min, delay_large_max);
    }
    else
    {
        vis.frame2test = frame + 1;
    }
}
} // namespace xray::render::RENDER_NAMESPACE
