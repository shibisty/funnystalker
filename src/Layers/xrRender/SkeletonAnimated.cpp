//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonAnimated.h"

// net232 (M1b.3): логика блендов, выборка и смешивание переехали в
// xray::anim::SkeletonAnimated (xrAnimation/SkeletonAnimated.cpp). Здесь - визуал.
namespace xray::render::RENDER_NAMESPACE
{
CKinematicsAnimated::CKinematicsAnimated() : CKinematics(nullptr)
{
    // поза своя: анимированная; CKinematics(nullptr) создал обычную - заменить
    xr_delete(m_pose);
    m_pose = xr_new<::xray::anim::SkeletonAnimated>(*this);
}

CKinematicsAnimated::~CKinematicsAnimated() = default; // позу удаляет ~CKinematics

void CKinematicsAnimated::Load(const char* N, IReader* data, u32 dwFlags)
{
    inherited::Load(N, data, dwFlags);
    // слоты движений (.omf или встроенные), части, пул блендов
    anim().LoadMotions(N, data);
}
} // namespace xray::render::RENDER_NAMESPACE
