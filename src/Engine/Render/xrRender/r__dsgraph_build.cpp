#include "stdafx.h"
#include <atomic>
#include "Engine/Render/xrRender/RenderPhaseCensus.h" // net335
#include "Engine/Render/xrRender/dg/dg_library.h" // mm11 (LW7a): lw::level_hidden

#include "FHierrarhyVisual.h"
#include "SkeletonCustom.h"
#include "Core/xrCore/Threading/ParallelFor.hpp"
#include "Engine/xrEngine/api/engine/IRenderable.h"

#include "FLOD.h"
#include "LightTrack.h"
#include "ParticleGroup.h"
#include "FTreeVisual.h"

namespace xray::render::RENDER_NAMESPACE
{
using namespace R_dsgraph;

////////////////////////////////////////////////////////////////////////////////////////////////////
// Scene graph actual insertion and sorting ////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
float r_ssaDISCARD;
float r_ssaDONTSORT;
float r_ssaLOD_A, r_ssaLOD_B;
float r_ssaGLOD_start, r_ssaGLOD_end;
float r_ssaHZBvsTEX;

ICF float CalcSSA(float& distSQ, Fvector& C, dxRender_Visual* V)
{
    float R = V->vis.sphere.R + 0;
    distSQ = RHost().View().vCameraPosition.distance_to_sqr(C) + EPS;
    return R / distSQ;
}
ICF float CalcSSA(float& distSQ, Fvector& C, float R)
{
    distSQ = RHost().View().vCameraPosition.distance_to_sqr(C) + EPS;
    return R / distSQ;
}

void R_dsgraph_structure::insert_dynamic(IRenderable* root, dxRender_Visual* pVisual, Fmatrix& xform, Fvector& Center)
{
    XR_EXCLUSIVE(m_excl, "render context: insert_dynamic"); // net770 (E5)
    ZoneScoped;

    CRender& RI = RImplementation;

    if (pVisual->vis.marker[context_id] == marker)
        return;
    pVisual->vis.marker[context_id] = marker;

#if RENDER == R_R1
    if (RI.o.vis_intersect && (pVisual->vis.accept_frame != RHost().Frame().dwFrame))
        return;
    pVisual->vis.accept_frame = RHost().Frame().dwFrame;
#endif

    float distSQ;
    float SSA = CalcSSA(distSQ, Center, pVisual);
    if (SSA <= r_ssaDISCARD)
        return;

    // Distortive geometry should be marked and R2 special-cases it
    // a) Allow to optimize RT order
    // b) Should be rendered to special distort buffer in another pass
    VERIFY(pVisual->shader._get());
    const Shader* vis_sh = pVisual->shader._get();
    ShaderElement* sh_d = vis_sh ? vis_sh->E[4]._get() : nullptr; // 4=L_special
    if (sh_d)
    {
        if (RImplementation.o.distortion && sh_d && sh_d->flags.bDistort && o.pmask[sh_d->flags.iPriority / 2])
        {
            mapDistort.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh_d })); // sh_d -> L_special
        }
    }

    // Select shader
    ShaderElement* sh = RImplementation.rimp_select_sh_dynamic(pVisual, distSQ, o.phase);
    if (nullptr == sh)
        return;
    if (!o.pmask[sh->flags.iPriority / 2])
        return;

    // HUD rendering
    if (root && root->renderable_HUD())
    {
        if (sh->flags.bStrictB2F)
        {
            mapHUDSorted.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh }));
            return;
        }
        mapHUD.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh }));

#if RENDER != R_R1
        if (sh->flags.bEmissive && sh_d)
            mapHUDEmissive.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh_d })); // sh_d -> L_special
#endif
        return;
    }

// Shadows registering
#if RENDER == R_R1
    RI.L_Shadows->add_element(_MatrixItem{ SSA, root, pVisual, xform });
#endif
    if (root && root->renderable_Invisible())
        return;

    // net339: чужая доля - в карты не идёт, но коробку записываем как обычно (матрица
    // дальнего каскада строится по всем отбрасывателям; сортируемые и следы не пишутся и так)
    if (split_skip(pVisual))
    {
#if RENDER != R_R1
        if (val_recorder && !sh->flags.bStrictB2F && !(sh->flags.bWmark && o.pmask_wmark))
        {
            Fbox3 temp;
            temp.xform(pVisual->vis.box, xform);
            val_recorder->push_back(temp);
        }
#endif
        return;
    }

    // strict-sorting selection
    if (sh->flags.bStrictB2F)
    {
        mapSorted.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh }));
        return;
    }

#if RENDER != R_R1
    // Emissive geometry should be marked and R2 special-cases it
    // a) Allow to skeep already lit pixels
    // b) Allow to make them 100% lit and really bright
    // c) Should not cast shadows
    // d) Should be rendered to accumulation buffer in the second pass
    if (sh->flags.bEmissive)
    {
        mapEmissive.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh_d })); // sh_d -> L_special
    }
    if (sh->flags.bWmark && o.pmask_wmark)
    {
        mapWmark.insert_anyway(distSQ, _MatrixItemS({ SSA, root, pVisual, xform, sh }));
        return;
    }
#endif

    for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass)
    {
        SPass* pass = sh->passes[iPass]._get();
        mapMatrix_T& map = mapMatrixPasses[sh->flags.iPriority / 2][iPass];
        mapMatrixItems& matrixItems = map[pass];

        // Create common node
        // NOTE: Invisible elements exist only in R1
        matrixItems.emplace_back(_MatrixItem{ SSA, root, pVisual, xform });

        // Need to sort for HZB efficient use
        if (SSA > matrixItems.ssa)
        {
            matrixItems.ssa = SSA;
        }
    }

#if RENDER != R_R1
    if (val_recorder)
    {
        Fbox3 temp;
        temp.xform(pVisual->vis.box, xform);
        val_recorder->push_back(temp);
    }
#endif
}

void R_dsgraph_structure::insert_static(dxRender_Visual* pVisual)
{
    XR_EXCLUSIVE(m_excl, "render context: insert_static"); // net770 (E5)
    ZoneScoped;
    if (pVisual->dg_gd3 && o.phase == CRender::PHASE_NORMAL && o.is_main_pass && RImplementation.gd3_on())
        return; // net891 (GD3): эту статику рисует отбор на GPU
    if (pVisual->dg_gd4 && o.phase == CRender::PHASE_SMAP && o.gd4_cascade >= 0 && RImplementation.gd4_on())
        return; // net896 (GD4): её тень в каскаде солнца рисует отбор на GPU

    CRender& RI = RImplementation;

    if (pVisual->vis.marker[context_id] == marker)
        return;
    pVisual->vis.marker[context_id] = marker;

#if RENDER == R_R1
    if (RI.o.vis_intersect && (pVisual->vis.accept_frame != RHost().Frame().dwFrame))
        return;
    pVisual->vis.accept_frame = RHost().Frame().dwFrame;
#endif

    float distSQ;
    float SSA = CalcSSA(distSQ, pVisual->vis.sphere.P, pVisual);
    // net691: тени источников - статика без отсева по размеру на экране (размер считается от камеры: издалека тонкая
    // палуба над лампой выпадала из карты тени, свет проходил сквозь неё - скрин 07.10, рубка баржи). Солнце - как было
    if (SSA <= r_ssaDISCARD && !(o.phase == CRender::PHASE_SMAP && !o.no_portals))
        return;

    // Distortive geometry should be marked and R2 special-cases it
    // a) Allow to optimize RT order
    // b) Should be rendered to special distort buffer in another pass
    VERIFY(pVisual->shader._get());
    const Shader* vis_sh = pVisual->shader._get();
    ShaderElement* sh_d = vis_sh ? vis_sh->E[4]._get() : nullptr; // 4=L_special
    if (sh_d)
    {
        if (RImplementation.o.distortion && sh_d && sh_d->flags.bDistort && o.pmask[sh_d->flags.iPriority / 2])
        {
            mapDistort.insert_anyway(distSQ, _MatrixItemS({ SSA, nullptr, pVisual, Fidentity, sh_d })); // sh_d -> L_special
        }
        // net1062 (GB2): стеклоблок - ещё и прозрачный проход (E[4]); отложенный элемент вырезает целые блоки
        if (sh_d->flags.bDgGlass && o.phase == CRender::PHASE_NORMAL && o.pmask[sh_d->flags.iPriority / 2])
        {
            mapSorted.insert_anyway(distSQ, _MatrixItemS({ SSA, nullptr, pVisual, Fidentity, sh_d }));
            ps_r_gb_seen = 1; // net1062: снимок сцены для прохода стекла (cb_scene_copy)
            static std::atomic<int> s_gb_n{ 0 };
            if (s_gb_n.fetch_add(1) < 3) // net1064: разбор - прозрачный проход стеклоблока попал в mapSorted
                Msg("* dg: glassblock sorted insert: visual %p, prio %d, pass %u", static_cast<void*>(pVisual), int(sh_d->flags.iPriority), u32(sh_d->passes.size()));
        }
    }

    // Select shader
    ShaderElement* sh = RImplementation.rimp_select_sh_static(pVisual, distSQ, o.phase);
    // net617: карта дождя - вода и стёкла (прозрачные, без элемента теней) элементом глубины o.sorted_smap.
    // net618: признак - приоритет прозрачного (2-3, :sorting(2, ...) у воды), а не строгая сортировка: у воды ЗП
    // :sorting(2, false) - bStrictB2F нет, вода в карту не попадала
    if (nullptr == sh && o.sorted_smap && o.phase == CRender::PHASE_SMAP && vis_sh && vis_sh->E[0]._get() &&
        vis_sh->E[0]->flags.iPriority / 2 == 1)
    {
        sh = o.sorted_smap;
        ++o.sorted_smap_count; // net620: разбор - сколько воды/стёкол попало в карту дождя
        if (o.sorted_smap_log) // net621: разбор - где они (центр, радиус), приоритет pmask
            DiagMsg("~ dg: rain smap transparent: at [%.1f %.1f %.1f] r %.1f, prio %d/%d, pmask %d", pVisual->vis.sphere.P.x,
                pVisual->vis.sphere.P.y, pVisual->vis.sphere.P.z, pVisual->vis.sphere.R, vis_sh->E[0]->flags.iPriority,
                sh->flags.iPriority, int(o.pmask[sh->flags.iPriority / 2]));
    }
    if (nullptr == sh)
        return;
    if (!o.pmask[sh->flags.iPriority / 2])
        return;

    if (sh_d && sh_d->flags.bDgGlass && o.phase == CRender::PHASE_NORMAL) // net1067: разбор - отложенный элемент блока дошёл до карт
    {
        static std::atomic<int> s_gb_cl{ 0 };
        if (s_gb_cl.fetch_add(1) < 4)
            Msg("* dg: glassblock classic: visual %p, sh prio %d, strictB2F %d, passes %u, gd3 %d", static_cast<void*>(pVisual),
                int(sh->flags.iPriority), int(sh->flags.bStrictB2F), u32(sh->passes.size()), int(pVisual->dg_gd3));
    }
    // net339: чужая доля - только коробка в запись отбрасывателей (см. insert_dynamic)
    if (split_skip(pVisual))
    {
#if RENDER != R_R1
        if (val_recorder && !sh->flags.bStrictB2F && !(sh->flags.bWmark && o.pmask_wmark))
            val_recorder->push_back(pVisual->vis.box);
#endif
        return;
    }

    // strict-sorting selection
    if (sh->flags.bStrictB2F)
    {
        // TODO: Выяснить, почему в единственном месте параметр ssa не используется
        // Визуально различий не замечено
        mapSorted.insert_anyway(distSQ, _MatrixItemS({ /*0*/SSA, nullptr, pVisual, Fidentity, sh }));
        return;
    }

#if RENDER != R_R1
    // Emissive geometry should be marked and R2 special-cases it
    // a) Allow to skeep already lit pixels
    // b) Allow to make them 100% lit and really bright
    // c) Should not cast shadows
    // d) Should be rendered to accumulation buffer in the second pass
    if (sh->flags.bEmissive && sh_d)
    {
        mapEmissive.insert_anyway(distSQ, _MatrixItemS({ SSA, nullptr, pVisual, Fidentity, sh_d })); // sh_d -> L_special
    }
    if (sh->flags.bWmark && o.pmask_wmark)
    {
        mapWmark.insert_anyway(distSQ, _MatrixItemS({ SSA, nullptr, pVisual, Fidentity, sh }));
        return;
    }
#endif

    if (val_feedback && counter_S == val_feedback_breakp)
        val_feedback->rfeedback_static(pVisual);

    counter_S++;

    for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass)
    {
        SPass* pass = sh->passes[iPass]._get();
        mapNormal_T& map = mapNormalPasses[sh->flags.iPriority / 2][iPass];
        mapNormalItems& normalItems = map[pass];

        normalItems.emplace_back(_NormalItem{ SSA, pVisual });

        // Need to sort for HZB efficient use
        if (SSA > normalItems.ssa)
        {
            normalItems.ssa = SSA;
        }
    }

#if RENDER != R_R1
    if (val_recorder)
    {
        val_recorder->push_back(pVisual->vis.box);
    }
#endif
}

////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
void R_dsgraph_structure::add_leafs_dynamic(IRenderable* root, dxRender_Visual* pVisual, Fmatrix& xform)
{
    XR_EXCLUSIVE(m_excl, "render context: add_leafs_dynamic"); // net770 (E5)
    ZoneScoped;

    if (nullptr == pVisual)
        return;

    // Visual is 100% visible - simply add it
    switch (pVisual->Type)
    {
    case MT_PARTICLE_GROUP:
    {
        // Add all children, doesn't perform any tests
        PS::CParticleGroup* pG = (PS::CParticleGroup*)pVisual;
        for (auto& it : pG->items)
        {
            PS::CParticleGroup::SItem& I = it;
            if (I._effect)
                add_leafs_dynamic(root, I._effect, xform);
            for (auto& pit : I._children_related)
                add_leafs_dynamic(root, pit, xform);
            for (auto& pit : I._children_free)
                add_leafs_dynamic(root, pit, xform);
        }
    }
        return;
    case MT_HIERRARHY:
    {
        // Add all children, doesn't perform any tests
        FHierrarhyVisual* pV = (FHierrarhyVisual*)pVisual;
        for (auto& i : pV->children)
        {
            //i->vis.obj_data = pV->getVisData().obj_data; // Наследники используют шейдерные данные от родительского визуала
                                                         // [use shader data from parent model, rather than it childrens]

            add_leafs_dynamic(root, i, xform);
        }
    }
        return;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
    {
        // Add all children, doesn't perform any tests
        CKinematics* pV = (CKinematics*)pVisual;
        BOOL _use_lod = FALSE;
        if (pV->m_lod)
        {
            Fvector Tpos;
            float D;
            xform.transform_tiny(Tpos, pV->vis.sphere.P);
            float ssa = CalcSSA(D, Tpos, pV->vis.sphere.R / 2.f); // assume dynamics never consume full sphere
            if (ssa < r_ssaLOD_A)
                _use_lod = TRUE;
        }
        if (_use_lod)
        {
            add_leafs_dynamic(root, pV->m_lod, xform);
        }
        else
        {
            pV->CalculateBones(TRUE);
            if (o.phase == CRender::PHASE_NORMAL)
            {
                pV->CalculateWallmarks(root ? root->renderable_HUD() : false); //. bug?
            }
            for (auto& i : pV->children)
            {
                //i->vis.obj_data = pV->getVisData().obj_data; // Наследники используют шейдерные данные от родительского визуала
                                                             // [use shader data from parent model, rather than it childrens]
                add_leafs_dynamic(root, i, xform);
            }
        }
    }
        return;
    default:
    {
        // General type of visual
        // Calculate distance to it's center
        Fvector Tpos;
        xform.transform_tiny(Tpos, pVisual->vis.sphere.P);
        insert_dynamic(root, pVisual, xform, Tpos);
    }
        return;
    }
}

void R_dsgraph_structure::add_leafs_static(dxRender_Visual* pVisual)
{
    XR_EXCLUSIVE(m_excl, "render context: add_leafs_static"); // net770 (E5)
    ZoneScoped;
    if (pVisual->dg_gd3 && o.phase == CRender::PHASE_NORMAL && o.is_main_pass && RImplementation.gd3_on())
        return; // net891 (GD3): эту статику рисует отбор на GPU
    if (pVisual->dg_gd4 && o.phase == CRender::PHASE_SMAP && o.gd4_cascade >= 0 && RImplementation.gd4_on())
        return; // net896 (GD4): её тень в каскаде солнца рисует отбор на GPU

    if (o.use_hom && !RImplementation.HOM.visible(pVisual->vis))
        return;

    // Visual is 100% visible - simply add it
    switch (pVisual->Type)
    {
    case MT_PARTICLE_GROUP:
    {
        // Xottab_DUTY: for dynamic objects we need matrixб
        // which is nullptr, when we use add_leafs_Static
        Log("Dynamic particles added via static procedure. Please, contact Xottab_DUTY and tell him about the issue.");
        NODEFAULT;

        // Add all children, doesn't perform any tests
        /*PS::CParticleGroup* pG = (PS::CParticleGroup*)pVisual;
        for (auto& it : pG->items)
        {
            PS::CParticleGroup::SItem& I = it;
            if (I._effect)
                add_leafs_Dynamic(I._effect);
            for (auto& pit : I._children_related)
                add_leafs_Dynamic(pit);
            for (auto& pit : I._children_free)
                add_leafs_Dynamic(pit);
        }*/
    }
    return;
    case MT_HIERRARHY:
    {
        // Add all children, doesn't perform any tests
        FHierrarhyVisual* pV = (FHierrarhyVisual*)pVisual;
        for (auto& i : pV->children)
        {
            //i->vis.obj_data = pV->getVisData().obj_data; // Наследники используют шейдерные данные от родительского визуала
                                                         // [use shader data from parent model, rather than it childrens]
            add_leafs_static(i);
        }
    }
    return;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
    {
        // Add all children, doesn't perform any tests
        CKinematics* pV = (CKinematics*)pVisual;
        pV->CalculateBones(TRUE);
        for (auto& i : pV->children)
        {
            //i->vis.obj_data = pV->getVisData().obj_data; // Наследники используют шейдерные данные от родительского визуала
                                                         // [use shader data from parent model, rather than it childrens]
            add_leafs_static(i);
        }
    }
    return;
    case MT_LOD:
    {
        FLOD* pV = (FLOD*)pVisual;
        float D;
        float ssa = CalcSSA(D, pV->vis.sphere.P, pV);
        ssa *= pV->lod_factor;
        bool fp4_skip = false; // net942 (FP4.2): щит группы заменён импостором GD5
        fp4_skip = pV->dg_fp4 && o.phase == CRender::PHASE_NORMAL && o.is_main_pass && RImplementation.fp4_on();
        if (ssa < r_ssaLOD_A && !fp4_skip)
        {
            if (ssa < r_ssaDISCARD && !(o.phase == CRender::PHASE_SMAP && !o.no_portals)) // net691
                return;
            mapLOD.insert_anyway(D, _LodItem({ ssa, pVisual }));
        }
#if RENDER != R_R1
        if (ssa > r_ssaLOD_B || o.phase == CRender::PHASE_SMAP)
#else
        if (ssa > r_ssaLOD_B)
#endif
        {
            // Add all children, doesn't perform any tests
            for (auto& i : pV->children)
            {
                //i->vis.obj_data = pV->getVisData().obj_data; // Наследники используют шейдерные данные от родительского визуала
                                                             // [use shader data from parent model, rather than it childrens]
                add_leafs_static(i);
            }
        }
    }
    return;
    case MT_TREE_PM:
    case MT_TREE_ST:
    {
        // General type of visual
        insert_static(pVisual);
    }
    return;
    default:
    {
        // General type of visual
        insert_static(pVisual);
    }
    return;
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////

/* Xottab_DUTY: this function is only called from add_Static,
 * but we need a matrix, which is nullptr at this point
BOOL R_dsgraph_structure::add_Dynamic(dxRender_Visual* pVisual, u32 planes) // normal processing
{
    // Check frustum visibility and calculate distance to visual's center
    Fvector Tpos; // transformed position
    EFC_Visible VIS;

    val_pTransform->transform_tiny(Tpos, pVisual->vis.sphere.P);
    VIS = View->testSphere(Tpos, pVisual->vis.sphere.R, planes);
    if (fcvNone == VIS)
        return FALSE;

    // If we get here visual is visible or partially visible
    switch (pVisual->Type)
    {
    case MT_PARTICLE_GROUP:
    {
        // Add all children, doesn't perform any tests
        PS::CParticleGroup* pG = (PS::CParticleGroup*)pVisual;
        for (auto& it : pG->items)
        {
            PS::CParticleGroup::SItem& I = it;
            if (fcvPartial == VIS)
            {
                if (I._effect)
                    add_Dynamic(I._effect, planes);
                for (auto& pit : I._children_related)
                    add_Dynamic(pit, planes);
                for (auto& pit : I._children_free)
                    add_Dynamic(pit, planes);
            }
            else
            {
                if (I._effect)
                    add_leafs_Dynamic(I._effect);
                for (auto& pit : I._children_related)
                    add_leafs_Dynamic(pit);
                for (auto& pit : I._children_free)
                    add_leafs_Dynamic(pit);
            }
        }
    }
    break;
    case MT_HIERRARHY:
    {
        // Add all children
        FHierrarhyVisual* pV = (FHierrarhyVisual*)pVisual;
        if (fcvPartial == VIS)
        {
            for (auto& i : pV->children)
                add_Dynamic(i, planes);
        }
        else
        {
            for (auto& i : pV->children)
                add_leafs_Dynamic(i);
        }
    }
    break;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
    {
        // Add all children, doesn't perform any tests
        CKinematics* pV = (CKinematics*)pVisual;
        BOOL _use_lod = FALSE;
        if (pV->m_lod)
        {
            Fvector Tpos2;
            float D;
            val_pTransform->transform_tiny(Tpos2, pV->vis.sphere.P);
            float ssa = CalcSSA(D, Tpos2, pV->vis.sphere.R / 2.f); // assume dynamics never consume full sphere
            if (ssa < r_ssaLOD_A)
                _use_lod = TRUE;
        }
        if (_use_lod)
        {
            add_leafs_Dynamic(pV->m_lod);
        }
        else
        {
            pV->CalculateBones(TRUE);
            pV->CalculateWallmarks(val_pObject ? val_pObject->renderable_HUD() : false); //. bug?
            for (auto& i : pV->children)
                add_leafs_Dynamic(i);
        }
    }
    break;
    default:
    {
        // General type of visual
        r_dsgraph_insert_dynamic(pVisual, Tpos);
    }
    break;
    }
    return TRUE;
}*/

void R_dsgraph_structure::add_static(dxRender_Visual* pVisual, const CFrustum& view, u32 planes)
{
    XR_EXCLUSIVE(m_excl, "render context: add_static"); // net770 (E5)
    ZoneScoped;
    if (pVisual->dg_gd3 && o.phase == CRender::PHASE_NORMAL && o.is_main_pass && RImplementation.gd3_on())
        return; // net891 (GD3): эту статику рисует отбор на GPU
    if (pVisual->dg_gd4 && o.phase == CRender::PHASE_SMAP && o.gd4_cascade >= 0 && RImplementation.gd4_on())
        return; // net896 (GD4): её тень в каскаде солнца рисует отбор на GPU

    vis_data& vis = pVisual->vis;

    // Check frustum visibility and calculate distance to visual's center
    const EFC_Visible VIS = view.testSAABB(vis.sphere.P, vis.sphere.R, vis.box.data(), planes);
    if (fcvNone == VIS)
        return;

    if (o.use_hom && !RImplementation.HOM.visible(vis))
        return;

    // If we get here visual is visible or partially visible
    switch (pVisual->Type)
    {
    case MT_PARTICLE_GROUP:
    {
        // Xottab_DUTY: for dynamic objects we need matrix,
        // which is nullptr, when we use add_Static
        Log("Dynamic particles added via static procedure. Please, contact Xottab_DUTY and tell him about the issue.");
        NODEFAULT;

        // Add all children, doesn't perform any tests
        /*PS::CParticleGroup* pG = (PS::CParticleGroup*)pVisual;
        for (auto& it : pG->items)
        {
            PS::CParticleGroup::SItem& I = it;
            if (fcvPartial == VIS)
            {
                if (I._effect)
                    add_Dynamic(I._effect, planes);
                for (auto& pit : I._children_related)
                    add_Dynamic(pit, planes);
                for (auto& pit : I._children_free)
                    add_Dynamic(pit, planes);
            }
            else
            {
                if (I._effect)
                    add_leafs_Dynamic(I._effect);
                for (auto& pit : I._children_related)
                    add_leafs_Dynamic(pit);
                for (auto& pit : I._children_free)
                    add_leafs_Dynamic(pit);
            }
        }*/
    }
    break;
    case MT_HIERRARHY:
    {
        // Add all children
        FHierrarhyVisual* pV = (FHierrarhyVisual*)pVisual;
        if (fcvPartial == VIS)
        {
            for (auto& i : pV->children)
                add_static(i, view, planes);
        }
        else
        {
            for (auto& i : pV->children)
                add_leafs_static(i);
        }
    }
    break;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
    {
        // Add all children, doesn't perform any tests
        CKinematics* pV = (CKinematics*)pVisual;
        pV->CalculateBones(TRUE);
        if (fcvPartial == VIS)
        {
            for (auto& i : pV->children)
                add_static(i, view, planes);
        }
        else
        {
            for (auto& i : pV->children)
                add_leafs_static(i);
        }
    }
    break;
    case MT_LOD:
    {
        FLOD* pV = (FLOD*)pVisual;
        float D;
        float ssa = CalcSSA(D, pV->vis.sphere.P, pV);
        ssa *= pV->lod_factor;
        bool fp4_skip = false; // net942 (FP4.2): щит группы заменён импостором GD5
        fp4_skip = pV->dg_fp4 && o.phase == CRender::PHASE_NORMAL && o.is_main_pass && RImplementation.fp4_on();
        if (ssa < r_ssaLOD_A && !fp4_skip)
        {
            if (ssa < r_ssaDISCARD && !(o.phase == CRender::PHASE_SMAP && !o.no_portals)) // net691
                return;
            mapLOD.insert_anyway(D, _LodItem({ ssa, pVisual }));
        }
#if RENDER != R_R1
        if (ssa > r_ssaLOD_B || o.phase == CRender::PHASE_SMAP)
#else
        if (ssa > r_ssaLOD_B)
#endif
        {
            // Add all children, perform tests
            for (auto& i : pV->children)
                add_leafs_static(i);
        }
    }
    break;
    case MT_TREE_ST:
    case MT_TREE_PM:
    {
        // General type of visual
        insert_static(pVisual);
    }
        return;
    default:
    {
        // General type of visual
        insert_static(pVisual);
    }
    break;
    }
}

void R_dsgraph_structure::load(const xr_vector<CSector::level_sector_data_t>& sectors_data,
    const xr_vector<CPortal::level_portal_data_t>& portals_data)
{
    ZoneScoped;

    const auto portals_count = portals_data.size();
    const auto sectors_count = sectors_data.size();

    Sectors.resize(sectors_count);
    Portals.resize(portals_count);

    for (u32 idx = 0; idx < portals_count; ++idx)
    {
        auto* portal = xr_new<CPortal>();
        Portals[idx] = portal;
    }

    for (u32 idx = 0; idx < sectors_count; ++idx)
    {
        auto* sector = xr_new<CSector>();

        sector->unique_id = static_cast<IRender_Sector::sector_id_t>(idx);
        sector->setup(sectors_data[idx], Portals);
        Sectors[idx] = sector;
    }

    for (u32 idx = 0; idx < portals_count; ++idx)
    {
        auto* portal = static_cast<CPortal*>(Portals[idx]);

        portal->setup(portals_data[idx], Sectors);
    }
}

void R_dsgraph_structure::unload()
{
    for (auto* sector : Sectors)
        xr_delete(sector);
    Sectors.clear();

    for (auto* portal : Portals)
        xr_delete(portal);
    Portals.clear();
}


// sub-space rendering - main procedure
void R_dsgraph_structure::build_subspace()
{
    XR_EXCLUSIVE(m_excl, "render context: build_subspace"); // net770 (E5)
    ZoneScoped;
    RPHASE_CENSUS("cull"); // net335

    // net460: одна сборка контекста за раз - иначе карты проходов (xr_fixed_map) пишут два потока
    struct BuildGuard
    {
        R_dsgraph_structure& g;
        explicit BuildGuard(R_dsgraph_structure& s) : g(s)
        {
            if (g.dbg_building.fetch_add(1) != 0)
            {
                static std::atomic<int> reported{ 0 };
                if (reported.fetch_add(1) < 8)
                    Msg("! render: context %u built from two threads at once (phase %u)", g.context_id, g.o.phase);
            }
        }
        ~BuildGuard() { g.dbg_building.fetch_sub(1); }
    } build_guard(*this);

    marker++; // !!! critical here
    // mm11 (LW7a): мир библиотеки - локация: уровень игры под ним не собирается (статика, динамика, свет)
    if (lw::level_hidden())
        return;

    if (o.precise_portals && RImplementation.rmPortals)
    {
        // Check if camera is too near to some portal - if so force DualRender
        Fvector box_radius;
        box_radius.set(o.query_box_side, o.query_box_side, o.query_box_side);
        Sectors_xrc.box_query(CDB::OPT_FULL_TEST, RImplementation.rmPortals, o.view_pos, box_radius);
        for (size_t K = 0; K < Sectors_xrc.r_count(); K++)
        {
            CPortal* pPortal = Portals[RImplementation.rmPortals->get_tris()[Sectors_xrc.r_begin()[K].id].dummy];
            pPortal->bDualRender = TRUE;
        }
    }

    if (o.is_main_pass && (o.sector_id == IRender_Sector::INVALID_SECTOR_ID))
    {
        if (RHost().HasLevel())
            RHost().HUD()->Render_Last(context_id);
        return;
    }

    // net456: без порталов (каскады солнца) - статика всех секторов по одной пирамиде. Обход порталов из
    // большого сектора с точки «солнце в 100 км» на кадр терял сектора (вагон целиком без теней на кадр)
    const bool no_portals = o.no_portals && !o.is_main_pass;
    if (no_portals)
    {
        if (RHost().DeviceFlags().test(rsDrawStatic))
        {
            for (CSector* sector : Sectors)
            {
                if (dxRender_Visual* root = sector ? sector->root() : nullptr)
                    add_static(root, o.view_frustum, o.view_frustum.getMask());
            }
        }
    }
    else
    {
    // Traverse sector/portal structure
    VERIFY(context_id < R__NUM_CONTEXTS);
    PortalTraverser.i_ctx = context_id; // net453: состояние секторов/порталов - своего контекста
    PortalTraverser.traverse(Sectors[o.sector_id], o.view_frustum, o.view_pos, o.xform, o.portal_traverse_flags);
    // net684: замер - набор видимых секторов основного прохода, при смене (dg_portal_dbg 4)
    if ((ps_dg_portal_dbg & 4) && o.is_main_pass)
    {
        string512 list{};
        for (CSector* s : PortalTraverser.r_sectors)
        {
            string16 one;
            xr_sprintf(one, " %d", int(s->unique_id));
            xr_strcat(list, one);
        }
        static string512 s_prev{};
        static u32 s_logged = 0;
        if (xr_strcmp(list, s_prev) && s_logged < 400)
        {
            ++s_logged;
            xr_strcpy(s_prev, list);
            DiagMsg("~ dg sectors: frame %u cam [%.2f,%.2f,%.2f] in %d:%s", RHost().Frame().dwFrame, o.view_pos.x,
                o.view_pos.y, o.view_pos.z, int(o.sector_id), list);
        }
    }

    // Determine visibility for static geometry hierarchy
#if 0
    static xr_vector<Task*> static_geo_tasks;
    static_geo_tasks.resize(PortalTraverser.r_sectors.size());
#endif

    if (RHost().DeviceFlags().test(rsDrawStatic))
    {
        for (u32 s_it = 0; s_it < PortalTraverser.r_sectors.size(); s_it++)
        {
            CSector* sector = PortalTraverser.r_sectors[s_it];
            dxRender_Visual* root = sector->root();
            //VERIFY(root->getType() == MT_HIERRARHY);

            const auto &children = static_cast<FHierrarhyVisual*>(root)->children;

            const auto& frustums = sector->r_frustums[context_id]; // net453
            for (u32 v_it = 0; v_it < frustums.size(); v_it++)
            {
#if 0
                const auto traverse_children = [&, this](const TaskRange<size_t>& range)
                {
                    for (size_t id = range.cbegin(); id != range.cend(); ++id)
                    {
                        const auto& view = frustums[v_it];
                        add_static(children[id], view, view.getMask());
                    }
                };

                if (o.mt_calculate) // NOTE: this code doesn't work until visuals maps are separated by worker ID.
                {
                    static_geo_tasks[s_it] = &xr_parallel_for(TaskRange<size_t>(0, children.size()), false, traverse_children);
                }
                else
                {
                    traverse_children(TaskRange<size_t>(0, children.size()));
                }
#else
                const auto& view = frustums[v_it];
                add_static(root, view, view.getMask());
#endif
            }
        }
    }
    } // net456: !no_portals

    const bool collect_dynamic_any = (o.spatial_types != 0) && RHost().DeviceFlags().test(rsDrawDynamic);

    if (collect_dynamic_any)
    {
        // Traverse object database
        RHost().SpatialSpace().q_frustum(lstRenderables, o.spatial_traverse_flags, o.spatial_types, o.view_frustum);

        if (o.spatial_traverse_flags & ISpatial_DB::O_ORDERED) // this should be inside of query functions
        {
            // Exact sorting order (front-to-back)
            // net1109: ключи (расстояние^2) считаем один раз, а не в каждом сравнении (2 виртуальных вызова + sqrt-free дистанция x N log N)
            {
                static thread_local xr_vector<std::pair<float, ISpatial*>> keyed;
                keyed.clear();
                keyed.reserve(lstRenderables.size());
                for (ISpatial* sp : lstRenderables)
                    keyed.emplace_back(sp->GetSpatialData().sphere.P.distance_to_sqr(o.view_pos), sp);
                std::sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (size_t i = 0; i < keyed.size(); ++i)
                    lstRenderables[i] = keyed[i].second;
            }
        }

        u32 uID_LTRACK = 0xffffffff;
        if (o.is_main_pass) // temporary
        {
            if (o.phase == CRender::PHASE_NORMAL)
            {
                RImplementation.uLastLTRACK++;
                if (!lstRenderables.empty())
                    uID_LTRACK = RImplementation.uLastLTRACK % lstRenderables.size();

                // update light-vis for current entity / actor
                IRenderable* O = RHost().ViewEntityRenderable();
                if (O)
                {
                    CROS_impl* R = (CROS_impl*)O->renderable_ROS();
                    if (R)
                        R->update(O);
                }
            }
        }

        const bool collect_lights = o.spatial_types & STYPE_LIGHTSOURCE;

        // Determine visibility for dynamic part of scene
        for (u32 o_it = 0; o_it < lstRenderables.size(); o_it++)
        {
            ISpatial* spatial = lstRenderables[o_it];
            if (o.is_main_pass)
            {
                const auto& entity_pos = spatial->spatial_sector_point();
                const auto sector_id = detect_sector(entity_pos);
                spatial->spatial_updatesector(sector_id);
            }
            const auto& data = spatial->GetSpatialData();
            const auto& [type, sphere, sector_id] = std::tuple(data.type, data.sphere, data.sector_id);
            if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
                continue; // disassociated from S/P structure
            auto* sector = Sectors[sector_id];

            if (collect_lights && (type & STYPE_LIGHTSOURCE))
            {
                // lightsource
                light* L = (light*)spatial->dcast_Light();
                VERIFY(L);
                float lod = L->get_LOD();
                if (lod > EPS_L)
                {
                    // TODO: check for HOM flag
                    vis_data& vis = L->get_homdata();
                    if (RImplementation.HOM.visible(vis))
                        RImplementation.Lights.add_light(L);
                }
                continue;
            }

            if (no_portals)
            {
                // net456: динамика уже отсечена q_frustum по o.view_frustum
                IRenderable* renderable = spatial->dcast_Renderable();
                if (nullptr == renderable)
                    continue;
                frame_census::Scope rr_census("rr_shadow", typeid(*renderable).name());
                renderable->renderable_Render(context_id, nullptr);
                continue;
            }

            if (PortalTraverser.i_marker != sector->r_marker[context_id])
                continue; // inactive (untouched) sector
            const auto& frustums = sector->r_frustums[context_id]; // net453
            for (u32 v_it = 0; v_it < frustums.size(); v_it++)
            {
                const CFrustum& view = frustums[v_it];
                if (!view.testSphere_dirty(spatial->GetSpatialData().sphere.P, spatial->GetSpatialData().sphere.R))
                    continue;

                if (o.is_main_pass)
                {
                    if (type & STYPE_RENDERABLE)
                    {
                        // renderable
                        IRenderable* renderable = spatial->dcast_Renderable();
                        VERIFY(renderable);

                        // Occlusion
                        //	casting is faster then using getVis method
                        vis_data& v_orig = ((dxRender_Visual*)renderable->GetRenderData().visual)->vis;
                        vis_data v_copy = v_orig;
                        v_copy.box.xform(renderable->GetRenderData().xform);
                        BOOL bVisible = RImplementation.HOM.visible(v_copy);
                        memcpy(v_orig.marker, v_copy.marker, sizeof(v_copy.marker));
                        v_orig.accept_frame = v_copy.accept_frame;
                        v_orig.hom_frame = v_copy.hom_frame;
                        v_orig.hom_tested = v_copy.hom_tested;
                        if (!bVisible)
                            break; // exit loop on frustums

                        // update light-vis for selected entity
                        if (o_it == uID_LTRACK && renderable->renderable_ROS())
                        {
                            // track lighting environment
                            CROS_impl* T = (CROS_impl*)renderable->renderable_ROS();
                            T->update(renderable);
                        }

                        // Rendering
                        // net400 (T0): код игры, вызванный рендером, - по классам объектов (на каком потоке - +w)
                        frame_census::Scope rr_census("rr", typeid(*renderable).name());
                        renderable->renderable_Render(context_id, renderable);
                    }
                    break; // exit loop on frustums
                }
                else
                {
                    // renderable
                    IRenderable* renderable = spatial->dcast_Renderable();
                    if (nullptr == renderable)
                        continue; // unknown, but renderable object (r1_glow???)

                    frame_census::Scope rr_census("rr_shadow", typeid(*renderable).name()); // net400
                    renderable->renderable_Render(context_id, nullptr);
                }
            }
        }

        if (RHost().HasLevel())
        {
#if RENDER != R_R1
            // Actor Shadow (Sun + Light)
            if (o.phase == CRender::PHASE_SMAP && ps_r__common_flags.test(RFLAG_ACTOR_SHADOW))
            {
                do
                {
                    ISpatial* viewEntity = RHost().ViewEntitySpatial();
                    if (viewEntity == nullptr)
                        break;
                    const auto& entity_pos = viewEntity->spatial_sector_point();
                    viewEntity->spatial_updatesector(detect_sector(entity_pos));
                    const auto sector_id = viewEntity->GetSpatialData().sector_id;
                    if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
                        break; // disassociated from S/P structure
                    if (no_portals) // net456: одна пирамида
                    {
                        if (o.view_frustum.testSphere_dirty(
                            viewEntity->GetSpatialData().sphere.P, viewEntity->GetSpatialData().sphere.R))
                            RHost().HUD()->Render_First(context_id);
                        break;
                    }
                    CSector* sector = Sectors[sector_id];
                    if (PortalTraverser.i_marker != sector->r_marker[context_id])
                        break; // inactive (untouched) sector
                    for (const CFrustum& view : sector->r_frustums[context_id]) // net453
                    {
                        if (!view.testSphere_dirty(
                            viewEntity->GetSpatialData().sphere.P, viewEntity->GetSpatialData().sphere.R))
                            continue;

                        // renderable
                        RHost().HUD()->Render_First(context_id);
                    }
                } while (0);
            }
#endif

            if (o.is_main_pass)
            {
                if (o.phase == CRender::PHASE_NORMAL)
                    RHost().HUD()->Render_Body(context_id); // net451: ноги и тело от первого лица
                RHost().HUD()->Render_Last(context_id);
            }
        }
    }

#if 0
    // wait for static geo collecting to be done.
    for (auto* task : static_geo_tasks)
    {
        if (task)
            TaskScheduler->Wait(*task);
    }
#endif
}
} // namespace xray::render::RENDER_NAMESPACE
