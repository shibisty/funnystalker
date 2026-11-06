//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonCustom.h"

// net232 (M1b.3): расчёт позы (CalculateBones, CLBone, Bone_Calculate, добавочные
// трансформы) переехал в xray::anim::SkeletonPose (xrAnimation/SkeletonPose.cpp).
// Здесь - крючки ISkeletonHost: что поза просит у визуала.
namespace xray::render::RENDER_NAMESPACE
{
u32 CKinematics::HostTimeGlobal() { return RHost().Frame().dwTimeGlobal; }
u32 CKinematics::HostFrame() { return RHost().Frame().dwFrame; }
pcstr CKinematics::HostHudSection() { return RHost().PlayerHudSection(); }

shared_str CKinematics::HostDebugName()
{
#ifdef DEBUG
    return dbg_name;
#else
    return {};
#endif
}

void CKinematics::OnPoseCalculateBegin()
{
    if (Update_Visibility)
        Visibility_Update();
    RImplementation.BasicStats.Animation.Begin();
}

void CKinematics::OnPoseCalculateEnd() { RImplementation.BasicStats.Animation.End(); }

void CKinematics::OnPoseBounds(const Fbox& Box)
{
    // previous frame we have updated box - update sphere
    vis.box.vMin = (Box.vMin);
    vis.box.vMax = (Box.vMax);
    vis.box.getsphere(vis.sphere.P, vis.sphere.R);
#ifdef DEBUG
    // Validate
    VERIFY3(_valid(vis.box.vMin) && _valid(vis.box.vMax), "Invalid bones-xform in model", dbg_name.c_str());
    if (vis.sphere.R > 1000.f)
    {
        for (u16 ii = 0; ii < LL_BoneCount(); ++ii)
        {
            Fmatrix tr;
            tr = LL_GetTransform(ii);
            Log("bone ", LL_BoneName_dbg(ii));
            Log("bone_matrix", tr);
        }
        Log("end-------");
    }
    VERIFY3(vis.sphere.R < 1000.f, "Invalid bones-xform in model", dbg_name.c_str());
#endif
}
} // namespace xray::render::RENDER_NAMESPACE
