#pragma once
// net832 (A3.5.3.5b, doc/architecture_plan.md): описания состояний (смешивание, растеризация, глубина, сэмплер) -
// у движка, а не у объектов D3D11. Кэши состояний (dx11StateCache, dx11SamplerStateCache) отмечают описание при
// создании объекта; StateManager и PSO Diligent берут описание по указателю отсюда (модуль DG - реестр dg), а не
// GetDesc объекта D3D11 - на D3D12/Vulkan объект станет просто дескриптором. Вне DG - GetDesc, как раньше.
#include <type_traits>
#include "Engine/Render/xrRender/rhi/dx11StateUtils.h"

namespace xray::render
{

// описание объекта состояния: реестр (DG) или GetDesc; nullptr - умолчание D3D11
template <class Obj, class Desc>
inline void state_desc_of(Obj* obj, Desc& desc)
{
    if (!obj)
    {
        RENDER_NAMESPACE::dx11StateUtils::ResetDescription(desc);
        return;
    }
    obj->GetDesc(&desc); // net850: в модуле DG - rhi::StateObject (описание в самом объекте)
}

template <class Desc>
inline void state_desc_note(const void* obj, const Desc& desc)
{
    (void)obj; // net850: реестр описаний снят
    (void)desc;
}

inline void state_desc_forget(const void* obj)
{
    (void)obj; // net850
}
} // namespace xray::render
