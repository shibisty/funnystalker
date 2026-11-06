//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonCustom.h"
#include "SkeletonX.h"
#include <functional> // net462
#include "Core/xrCore/FMesh.hpp"
#include "ModelLoadStats.h" // net933
#include "Core/xrCore/cdb/Intersect.hpp"

#ifndef _EDITOR
#include "Core/xrCore/smart_cast.h"
#else
#include "Core/xrCore/xrAPI.h"
#endif

namespace xray::render::RENDER_NAMESPACE
{
//////////////////////////////////////////////////////////////////////
// net232 (M1b.3): поза - в xray::anim::SkeletonPose (xrAnimation). Здесь - визуал:
// меши-дети, LOD, следы, пик, отладка, крючки ISkeletonHost.
//////////////////////////////////////////////////////////////////////
#ifdef DEBUG
void CKinematics::DebugRender(Fmatrix& XFORM)
{
#ifndef USE_DX9 // when we don't have FFP support
    RCache.set_Shader(RImplementation.m_WireShader);
#endif

    CalculateBones();

    CBoneData::BoneDebug dbgLines;
    (*m_pose->bones)[m_pose->iRoot]->DebugQuery(dbgLines);

    Fvector Z;
    Z.set(0, 0, 0);
    Fvector H1;
    H1.set(0.01f, 0.01f, 0.01f);
    Fvector H2;
    H2.mul(H1, 2);
    for (u32 i = 0; i < dbgLines.size(); i += 2)
    {
        Fmatrix& M1 = m_pose->bone_instances[dbgLines[i]].mTransform;
        Fmatrix& M2 = m_pose->bone_instances[dbgLines[i + 1]].mTransform;

        Fvector P1, P2;
        M1.transform_tiny(P1, Z);
        M2.transform_tiny(P2, Z);
        RCache.dbg_DrawLINE(XFORM, P1, P2, color_xrgb(0, 255, 0));

        Fmatrix M;
        M.mul_43(XFORM, M2);
        RCache.dbg_DrawOBB(M, H1, color_xrgb(255, 255, 255));
        RCache.dbg_DrawOBB(M, H2, color_xrgb(255, 255, 255));
    }

    for (u32 b = 0; b < m_pose->bones->size(); b++)
    {
        Fobb& obb = (*m_pose->bones)[b]->obb;
        Fmatrix& Mbone = m_pose->bone_instances[b].mTransform;
        Fmatrix Mbox;
        obb.xform_get(Mbox);
        Fmatrix X;
        X.mul(Mbone, Mbox);
        Fmatrix W;
        W.mul(XFORM, X);
        RCache.dbg_DrawOBB(W, obb.m_halfsize, color_xrgb(0, 0, 255));
    }
}
#endif

CKinematics::CKinematics() : CKinematics(nullptr) {}

CKinematics::CKinematics(xray::anim::SkeletonPose* pose)
    : m_pose(pose ? pose : xr_new<xray::anim::SkeletonPose>(*this))
{
    m_is_original_lod = false;
}

CKinematics::~CKinematics()
{
    xr_delete(m_pose); // экземпляры костей (и блендов) уходят вместе с позой
    // wallmarks
    ClearWallmarks();

    if (m_lod)
    {
        if (CKinematics* lod_kinematics = dynamic_cast<CKinematics*>(m_lod))
        {
            if (lod_kinematics->m_is_original_lod)
            {
                lod_kinematics->Release();
            }
        }

        xr_delete(m_lod);
    }
}

CSkeletonX* CKinematics::LL_GetChild(u32 idx)
{
    IRenderVisual* V = children[idx];
    CSkeletonX* B = dynamic_cast<CSkeletonX*>(V);
    return B;
}

void CKinematics::Load(const char* N, IReader* data, u32 dwFlags)
{
    // Msg              ("skeleton: %s",N);
    namespace ms = xray::render::model_stats; // net933
    {
        ms::Scope s(ms::acc().children_ns);
        inherited::Load(N, data, dwFlags);
    }

    m_lod = nullptr;
    // loading lods

    IReader* LD = data->open_chunk(OGF_S_LODS);
    if (LD)
    {
        string_path short_name;
        xr_strcpy(short_name, sizeof(short_name), N);

        if (strext(short_name))
            *strext(short_name) = 0;
        // From stream
        {
            string_path lod_name;
            LD->r_string(lod_name, sizeof(lod_name));
            //.         strconcat       (sizeof(name_load),name_load, short_name, ":lod:", lod_name.c_str());
            if (auto* d = xray::render::model_async::ctx()) // net934: LOD по имени - через пул, на главном
            {
                d->later.emplace_back([this, ln = xr_string(lod_name)] {
                    m_lod = (dxRender_Visual*)RImplementation.model_CreateChild(ln.c_str(), nullptr);
                    if (CKinematics* lod_kinematics = dynamic_cast<CKinematics*>(m_lod))
                        lod_kinematics->m_is_original_lod = true;
                });
            }
            else
            {
            m_lod = (dxRender_Visual*)RImplementation.model_CreateChild(lod_name, nullptr);

            if (CKinematics* lod_kinematics = dynamic_cast<CKinematics*>(m_lod))
            {
                lod_kinematics->m_is_original_lod = true;
            }

            VERIFY3(m_lod, "Cant create LOD model for", N);
            }
            //VERIFY2(m_lod->Type==MT_HIERRARHY || m_lod->Type==MT_PROGRESSIVE ||
            //    m_lod->Type==MT_NORMAL,lod_name.c_str());
            /*
                strconcat(name_load, short_name, ":lod:1");
                m_lod = RImplementation.model_CreateChild(name_load, LD);
                VERIFY(m_lod->Type==MT_SKELETON_GEOMDEF_PM || m_lod->Type==MT_SKELETON_GEOMDEF_ST);
            */
        }
        LD->close();
    }

    // net232: скелетные чанки (user data, кости, родители, IK) читает поза
    {
        ms::Scope s(ms::acc().skeleton_ns);
        m_pose->LoadSkeleton(N, data, children.size());
    }

    // after load process
    {
        ms::Scope s(ms::acc().afterload_ns);
        for (u16 child_idx = 0; child_idx < (u16)children.size(); child_idx++)
            LL_GetChild(child_idx)->AfterLoad(this, child_idx);
    }

    // unique bone faces
    {
        ms::Scope s(ms::acc().faces_ns);
        for (u32 bone_idx = 0; bone_idx < m_pose->bones->size(); bone_idx++)
        {
            CBoneData* B = (*m_pose->bones)[bone_idx];
            for (u32 child_idx = 0; child_idx < children.size(); child_idx++)
            {
                CBoneData::FacesVec faces = B->child_faces[child_idx];
                std::sort(faces.begin(), faces.end());
                auto new_end = std::unique(faces.begin(), faces.end());
                faces.erase(new_end, faces.end());
                B->child_faces[child_idx].clear();
                B->child_faces[child_idx] = faces;
            }
        }
    }

    // reset update frame
    wm_frame = u32(-1);

    LL_Validate();
}

IC void iBuildGroups(CBoneData* B, xr_vector<u16>& tgt, u16 id, u16& last_id)
{
    if (B->IK_data.ik_flags.is(SJointIKData::flBreakable))
        id = ++last_id;
    tgt[B->GetSelfID()] = id;
    for (xr_vector<CBoneData*>::iterator bone_it = B->children.begin(); bone_it != B->children.end(); ++bone_it)
        iBuildGroups(*bone_it, tgt, id, last_id);
}

void CKinematics::LL_Validate()
{
    // check breakable
    BOOL bCheckBreakable = FALSE;
    for (u16 k = 0; k < LL_BoneCount(); k++)
    {
        if (LL_GetData(k).IK_data.ik_flags.is(SJointIKData::flBreakable) && (LL_GetData(k).IK_data.type != jtNone))
        {
            bCheckBreakable = TRUE;
            break;
        }
    }

    if (bCheckBreakable)
    {
        BOOL bValidBreakable = TRUE;

#pragma todo("container is created in stack!")
        xr_vector<xr_vector<u16>> groups;
        LL_GetBoneGroups(groups);

#pragma todo("container is created in stack!")
        xr_vector<u16> b_parts(LL_BoneCount(), BI_NONE);
        CBoneData* root = &LL_GetData(LL_GetBoneRoot());
        u16 last_id = 0;
        iBuildGroups(root, b_parts, 0, last_id);

        for (u16 g = 0; g < (u16)groups.size(); ++g)
        {
            xr_vector<u16>& group = groups[g];
            u16 bp_id = b_parts[group[0]];
            for (u32 b = 1; b < groups[g].size(); b++)
                if (bp_id != b_parts[groups[g][b]])
                {
                    bValidBreakable = FALSE;
                    break;
                }
        }

        if (bValidBreakable == FALSE)
        {
            for (u16 k = 0; k < LL_BoneCount(); k++)
            {
                CBoneData& BD = LL_GetData(k);
                if (BD.IK_data.ik_flags.is(SJointIKData::flBreakable))
                    BD.IK_data.ik_flags.set(SJointIKData::flBreakable, FALSE);
            }
#ifdef DEBUG
            Msg("! ERROR: Invalid breakable object: '%s'", dbg_name.c_str());
#endif
        }
    }
}

void CKinematics::Copy(dxRender_Visual* P)
{
    inherited::Copy(P);

    CKinematics* pFrom = dynamic_cast<CKinematics*>(P);
    VERIFY(pFrom);
    m_pose->CopyShared(*pFrom->m_pose); // общие данные модели + свои экземпляры костей (и блендов)

    for (u32 i = 0; i < children.size(); i++)
        LL_GetChild(i)->SetParent(this);

    CalculateBones_Invalidate();

    m_lod = (pFrom->m_lod) ? (dxRender_Visual*)RImplementation.model_Duplicate(pFrom->m_lod) : 0;
}

void CKinematics::Spawn()
{
    inherited::Spawn();
    // bones, callbacks, root (у анимированной позы - ещё бленды)
    m_pose->Spawn();
    // wallmarks
    ClearWallmarks();
    Visibility_Invalidate();
}

void CKinematics::Depart()
{
    inherited::Depart();
    // wallmarks
    ClearWallmarks();

    // unmask all bones
    m_pose->Depart();
    // visibility
    children.insert(children.end(), children_invisible.begin(), children_invisible.end());
    children_invisible.clear();
}

void CKinematics::Release()
{
    // bones, user data, bone maps (общие данные модели)
    m_pose->ReleaseShared();

    inherited::Release();
}

void CKinematics::Visibility_Update()
{
    ZoneScoped;

    Update_Visibility = FALSE;
    // check visible
    for (u32 c_it = 0; c_it < children.size(); c_it++)
    {
        CSkeletonX* _c = dynamic_cast<CSkeletonX*>(children[c_it]);
        VERIFY(_c);
        if (!_c->has_visible_bones())
        {
            // move into invisible list
            children_invisible.push_back(children[c_it]);
            std::swap(children[c_it], children.back());
            children.pop_back();
        }
    }

    // check invisible
    for (u32 _it = 0; _it < children_invisible.size(); _it++)
    {
        CSkeletonX* _c = dynamic_cast<CSkeletonX*>(children_invisible[_it]);
        VERIFY(_c);
        if (_c->has_visible_bones())
        {
            // move into visible list
            children.push_back(children_invisible[_it]);
            std::swap(children_invisible[_it], children_invisible.back());
            children_invisible.pop_back();
        }
    }
}

void BuildMatrix(Fmatrix& mView, float invsz, const Fvector norm, const Fvector& from)
{
    // build projection
    Fmatrix mScale;
    Fvector at, up, right, y;
    at.sub(from, norm);
    y.set(0, 1, 0);
    if (_abs(norm.y) > .99f)
        y.set(1, 0, 0);
    right.crossproduct(y, norm);
    up.crossproduct(norm, right);
    mView.build_camera(from, at, up);
    mScale.scale(invsz, invsz, invsz);
    mView.mulA_43(mScale);
}
void CKinematics::EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id)
{
    for (u32 i = 0; i < children.size(); i++)
        LL_GetChild(i)->EnumBoneVertices(C, bone_id);
}

using OBBVec = xr_vector<Fobb>;

bool CKinematics::PickBone(const Fmatrix& parent_xform, IKinematics::pick_result& r, float dist, const Fvector& start,
    const Fvector& dir, u16 bone_id)
{
    Fvector S, D; // normal     = {0,0,0}
    // transform ray from world to model
    Fmatrix P;
    P.invert(parent_xform);
    P.transform_tiny(S, start);
    P.transform_dir(D, dir);
    for (u32 i = 0; i < children.size(); i++)
        if (LL_GetChild(i)->PickBone(r, dist, S, D, bone_id))
        {
            parent_xform.transform_dir(r.normal);
            parent_xform.transform_tiny(r.tri[0]);
            parent_xform.transform_tiny(r.tri[1]);
            parent_xform.transform_tiny(r.tri[2]);
            return true;
        }
    return false;
}

void CKinematics::AddWallmark(
    const Fmatrix* parent_xform, const Fvector3& start, const Fvector3& dir, ref_shader shader, float size)
{
    ZoneScoped;

    Fvector S, D, normal = {0, 0, 0};
    // transform ray from world to model
    Fmatrix P;
    P.invert(*parent_xform);
    P.transform_tiny(S, start);
    P.transform_dir(D, dir);
    // find pick point
    float dist = flt_max;
    BOOL picked = FALSE;

    using OBBVec = xr_vector<Fobb>;
    OBBVec cache_obb;
    cache_obb.resize(LL_BoneCount());
    IKinematics::pick_result r;
    r.normal = normal;
    r.dist = dist;
    for (u16 k = 0; k < LL_BoneCount(); k++)
    {
        CBoneData& BD = LL_GetData(k);
        if (LL_GetBoneVisible(k) && !BD.shape.flags.is(SBoneShape::sfNoPickable))
        {
            Fobb& obb = cache_obb[k];
            obb.transform(BD.obb, LL_GetBoneInstance(k).mTransform);
            if (CDB::TestRayOBB(S, D, obb))
                for (u32 i = 0; i < children.size(); i++)
                {
                    if (LL_GetChild(i)->PickBone(r, dist, S, D, k))
                    {
                        picked = TRUE;
                        dist = r.dist;
                        normal = r.normal;
                        // dynamics set wallmarks bug fix
                    }
                }
        }
    }
    if (!picked)
        return;

    // calculate contact point
    Fvector cp;
    cp.mad(S, D, dist);

    // collect collide boxes
    Fsphere test_sphere;
    test_sphere.set(cp, size);
    xr_vector<u16> test_bones;
    test_bones.reserve(LL_BoneCount());
    for (u16 k = 0; k < LL_BoneCount(); k++)
    {
        CBoneData& BD = LL_GetData(k);
        if (LL_GetBoneVisible(k) && !BD.shape.flags.is(SBoneShape::sfNoPickable))
        {
            Fobb& obb = cache_obb[k];
            if (CDB::TestSphereOBB(test_sphere, obb))
                test_bones.push_back(k);
        }
    }

    // find similar wm
    for (u32 wm_idx = 0; wm_idx < wallmarks.size(); wm_idx++)
    {
        intrusive_ptr<CSkeletonWallmark>& wm = wallmarks[wm_idx];
        if (wm->Similar(shader, cp, 0.02f))
        {
            if (wm_idx < wallmarks.size() - 1)
                wm = wallmarks.back();
            wallmarks.pop_back();
            break;
        }
    }

    // ok. allocate wallmark
    intrusive_ptr<CSkeletonWallmark> wm = xr_new<CSkeletonWallmark>(this, parent_xform, shader, cp, RHost().Frame().fTimeGlobal);
    wm->m_LocalBounds.set(cp, size * 2.f);
    wm->XFORM()->transform_tiny(wm->m_Bounds.P, cp);
    wm->m_Bounds.R = wm->m_LocalBounds.R;

    Fvector tmp;
    tmp.invert(D);
    normal.add(tmp).normalize();

    // build UV projection matrix
    Fmatrix mView, mRot;
    BuildMatrix(mView, 1 / (0.9f * size), normal, cp);
    mRot.rotateZ(::Random.randF(deg2rad(-20.f), deg2rad(20.f)));
    mView.mulA_43(mRot);

    // fill vertices
    for (u32 i = 0; i < children.size(); i++)
    {
        CSkeletonX* S = LL_GetChild(i);
        for (auto b_it = test_bones.begin(); b_it != test_bones.end(); ++b_it)
            S->FillVertices(mView, *wm, normal, size, *b_it);
    }

    wallmarks.push_back(wm);
}

void CKinematics::CalculateWallmarks(bool hud)
{
    ZoneScoped;

    if (!wallmarks.empty() && (wm_frame != RHost().Frame().dwFrame))
    {
        wm_frame = RHost().Frame().dwFrame;
        bool need_remove = false;
        for (auto it = wallmarks.begin(); it != wallmarks.end(); ++it)
        {
            intrusive_ptr<CSkeletonWallmark>& wm = *it;
            float w = (RHost().Frame().fTimeGlobal - wm->TimeStart()) / ps_r__WallmarkTTL;
            if (w < 1.f)
            {
                // append wm to WallmarkEngine
                if (!hud && RImplementation.ViewBase.testSphere_dirty(wm->m_Bounds.P, wm->m_Bounds.R))
                    RImplementation.add_SkeletonWallmark(wm);
            }
            else
            {
                // remove wallmark
                need_remove = true;
            }
        }
        if (need_remove)
        {
            const auto new_end = std::remove_if(wallmarks.begin(), wallmarks.end(), [](const intrusive_ptr<CSkeletonWallmark> x)
            {
                return x == nullptr;
            });
            wallmarks.erase(new_end, wallmarks.end());
        }
    }
}

void CKinematics::RenderWallmark(intrusive_ptr<CSkeletonWallmark> wm, FVF::LIT*& V)
{
    ZoneScoped;

    VERIFY(wm);
    VERIFY(V);
    VERIFY2(m_pose->bones, "Invalid visual. Bones already released.");
    VERIFY2(m_pose->bone_instances, "Invalid visual. bone_instances already deleted.");

    if ((wm == nullptr) || (nullptr == m_pose->bones) || (nullptr == m_pose->bone_instances))
        return;

    // skin vertices
    for (u32 f_idx = 0; f_idx < wm->m_Faces.size(); f_idx++)
    {
        CSkeletonWallmark::WMFace F = wm->m_Faces[f_idx];
        float w = (RHost().Frame().fTimeGlobal - wm->TimeStart()) / ps_r__WallmarkTTL;
        for (u32 k = 0; k < 3; k++)
        {
            Fvector P;
            if (F.bone_id[k][0] == F.bone_id[k][1])
            {
                // 1-link
                Fmatrix& xform0 = LL_GetBoneInstance(F.bone_id[k][0]).mRenderTransform;
                xform0.transform_tiny(P, F.vert[k]);
            }
            else if (F.bone_id[k][1] == F.bone_id[k][2])
            {
                // 2-link
                Fvector P0, P1;
                Fmatrix& xform0 = LL_GetBoneInstance(F.bone_id[k][0]).mRenderTransform;
                Fmatrix& xform1 = LL_GetBoneInstance(F.bone_id[k][1]).mRenderTransform;
                xform0.transform_tiny(P0, F.vert[k]);
                xform1.transform_tiny(P1, F.vert[k]);
                P.lerp(P0, P1, F.weight[k][0]);
            }
            else if (F.bone_id[k][2] == F.bone_id[k][3])
            {
                // 3-link
                Fvector P0, P1, P2;
                Fmatrix& xform0 = LL_GetBoneInstance(F.bone_id[k][0]).mRenderTransform;
                Fmatrix& xform1 = LL_GetBoneInstance(F.bone_id[k][1]).mRenderTransform;
                Fmatrix& xform2 = LL_GetBoneInstance(F.bone_id[k][2]).mRenderTransform;
                xform0.transform_tiny(P0, F.vert[k]);
                xform1.transform_tiny(P1, F.vert[k]);
                xform2.transform_tiny(P2, F.vert[k]);
                float w0 = F.weight[k][0];
                float w1 = F.weight[k][1];
                P0.mul(w0);
                P1.mul(w1);
                P2.mul(1 - w0 - w1);
                P = P0;
                P.add(P1);
                P.add(P2);
            }
            else
            {
                // 4-link
                Fvector PB[4];
                for (int i = 0; i < 4; ++i)
                {
                    Fmatrix& xform = LL_GetBoneInstance(F.bone_id[k][i]).mRenderTransform;
                    xform.transform_tiny(PB[i], F.vert[k]);
                }

                float s = 0.f;
                for (int i = 0; i < 3; ++i)
                {
                    PB[i].mul(F.weight[k][i]);
                    s += F.weight[k][i];
                }
                PB[3].mul(1 - s);

                P = PB[0];
                for (int i = 1; i < 4; ++i)
                    P.add(PB[i]);
            }
            wm->XFORM()->transform_tiny(V->p, P);
            V->t.set(F.uv[k]);
            int aC = iFloor(w * 255.f);
            clamp(aC, 0, 255);
            V->color = color_rgba(128, 128, 128, aC);
            V++;
        }
    }
    wm->XFORM()->transform_tiny(wm->m_Bounds.P, wm->m_LocalBounds.P);
}

void CKinematics::ClearWallmarks()
{
    //  for (auto it=wallmarks.begin(); it!=wallmarks.end(); it++)
    //      xr_delete   (*it);
    wallmarks.clear();
}

int CKinematics::LL_GetBoneGroups(xr_vector<xr_vector<u16>>& groups)
{
    groups.resize(children.size());
    for (u16 bone_idx = 0; bone_idx < (u16)m_pose->bones->size(); bone_idx++)
    {
        CBoneData* B = (*m_pose->bones)[bone_idx];
        for (u32 child_idx = 0; child_idx < children.size(); child_idx++)
        {
            if (!B->child_faces[child_idx].empty())
            {
                groups[child_idx].push_back(bone_idx);
            }
        }
    }
    return groups.size();
}

#ifdef DEBUG
CSkeletonWallmark::~CSkeletonWallmark()
{
    if (used_in_render != u32(-1))
    {
        Msg("used_in_render=%d", used_in_render);
        VERIFY(used_in_render == u32(-1));
    }
}
#endif
// net451: см. SkeletonCustom.h
const CKinematics::BodyHide& CKinematics::body_hide(u8 level)
{
    BodyHide& h = m_body_hide;
    if (h.level == level)
        return h;
    h = BodyHide{};
    h.level = level;
    const u16 count = LL_BoneCount();
    if (count > 64)
        return h;
    // net462: срез по высоте позы привязки
    xr_vector<Fmatrix> binds;
    LL_GetBindTransform(binds);
    if (binds.size() < count)
        return h;
    float lo = flt_max, hi = -flt_max;
    for (u16 b = 0; b < count; ++b)
    {
        lo = std::min(lo, binds[b].c.y);
        hi = std::max(hi, binds[b].c.y);
    }
    const float pct = float(std::min<u8>(level, 101) - 1) / 100.f;
    const float cut = hi - pct * (hi - lo) + 0.01f; // 100 % - выше всех костей
    const u16 spine = LL_BoneID("bip01_spine");
    // порядок костей не важен: родитель считается рекурсивно (state: 0 - не считана, 1 - видна, 2 - скрыта)
    u8 state[64]{};
    const auto parent = [&](u16 b) -> u16 {
        const u16 p = LL_GetData(b).GetParentID();
        return p < count && p != b ? p : BI_NONE;
    };
    const auto is_upper = [&](u16 b) {
        for (u16 c = b, guard = 0; c != BI_NONE && guard < 64; c = parent(c), ++guard)
            if (c == spine)
                return true;
        return false;
    };
    const std::function<bool(u16)> resolve = [&](u16 b) -> bool {
        if (state[b])
            return state[b] == 2;
        state[b] = 1; // защита от цикла
        const u16 p = parent(b);
        const bool p_hidden = p != BI_NONE && resolve(p);
        const bool hidden = pct < 1.f && (binds[b].c.y > cut || (p_hidden && is_upper(b)));
        if (hidden)
        {
            state[b] = 2;
            h.mask |= u64(1) << b;
            h.root[b] = p_hidden ? h.root[p] : b;
        }
        return hidden;
    };
    for (u16 b = 0; b < count; ++b)
        resolve(b);
    h.ok = h.mask != 0;
    u32 n = 0;
    for (u16 b = 0; b < count; ++b)
        n += u32((h.mask >> b) & 1);
    Msg("* fp body: show %d%%, cut %.2f m (bones %.2f..%.2f), hidden %u of %u bones", int(level) - 1, cut, lo, hi, n,
        u32(count));
    return h;
}

void CKinematics::dg_bones_frame()
{
    const u32 frame = RHost().Frame().dwFrame;
    if (frame == m_dg_frame.load(std::memory_order_acquire))
        return;
    // net763: несколько потоков рисуют одну модель (каскады солнца параллельно) - первый обновляет,
    // остальные ждут; раньше resize/swap вектора шли одновременно (heap-use-after-free под ASan)
    std::lock_guard lock(m_dg_lock);
    const u32 last = m_dg_frame.load(std::memory_order_relaxed);
    if (frame == last)
        return;
    const u16 count = LL_BoneCount();
    const bool next = last != u32(-1) && frame == last + 1 && m_dg_cur.size() == count;
    if (next)
        m_dg_prev.swap(m_dg_cur);
    m_dg_cur.resize(count);
    for (u16 id = 0; id < count; ++id)
        m_dg_cur[id] = LL_GetTransform_R(id);
    if (!next)
        m_dg_prev = m_dg_cur;
    m_dg_frame.store(frame, std::memory_order_release);
}

} // namespace xray::render::RENDER_NAMESPACE
