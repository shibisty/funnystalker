//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonAnimated.h"
#include "ModelLoadStats.h" // net932
#include <memory>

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
    if (auto* d = xray::render::model_async::ctx()) // net934: motions_container без замка - движения на главном
    {
        // данные модели живут только во время Load - копия читателя (позиция сохраняется)
        const u8* base = static_cast<const u8*>(data->pointer()) - data->tell();
        auto copy = std::make_shared<xr_vector<u8>>(base, base + data->length());
        const size_t pos = data->tell();
        d->motions.emplace_back([this, n = xr_string(N), copy, pos] {
            IReader r(copy->data(), copy->size());
            r.seek(pos);
            xray::render::model_stats::Scope ms(xray::render::model_stats::acc().motions_ns);
            anim().LoadMotions(n.c_str(), &r);
        });
        return;
    }
    xray::render::model_stats::Scope ms(xray::render::model_stats::acc().motions_ns); // net932
    anim().LoadMotions(N, data);
}
} // namespace xray::render::RENDER_NAMESPACE
