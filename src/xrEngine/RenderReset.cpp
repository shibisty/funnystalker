#include "stdafx.h"

#include "IRenderResettable.h"

#include <algorithm>

// Registration order matters: holders are detached in order and re-attached in
// reverse, so a holder that depends on an earlier one is torn down first and
// rebuilt last. A plain vector preserves that order.
static xr_vector<IRenderResettable*>& registry()
{
    static xr_vector<IRenderResettable*> s_list;
    return s_list;
}

void RenderReset_Register(IRenderResettable* holder)
{
    if (!holder)
        return;

    auto& list = registry();
    if (std::find(list.begin(), list.end(), holder) != list.end())
        return; // already registered

    list.push_back(holder);
}

void RenderReset_Unregister(IRenderResettable* holder)
{
    if (!holder)
        return;

    auto& list = registry();
    const auto it = std::find(list.begin(), list.end(), holder);
    if (it != list.end())
        list.erase(it);
}

void RenderReset_DetachAll()
{
    auto& list = registry();
    DiagMsg("~ RenderReset: detaching %u holder(s)", (u32)list.size());
    for (IRenderResettable* holder : list)
        holder->OnRendererDetach();
}

void RenderReset_AttachAll()
{
    auto& list = registry();
    DiagMsg("~ RenderReset: attaching %u holder(s)", (u32)list.size());
    for (auto it = list.rbegin(); it != list.rend(); ++it)
        (*it)->OnRendererAttach();
}
