#include "stdafx.h"

#include "RendererRebuildable.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
constexpr size_t not_registered = size_t(-1);

xr_vector<renderer_rebuildable*>& registry()
{
    static xr_vector<renderer_rebuildable*> s_list;
    return s_list;
}

Lock& registry_lock()
{
    static Lock s_lock;
    return s_lock;
}
} // namespace

renderer_rebuildable::renderer_rebuildable() : m_registry_index(not_registered)
{
    ScopeLock lock{ &registry_lock() };
    auto& list = registry();
    m_registry_index = list.size();
    list.push_back(this);
}

renderer_rebuildable::~renderer_rebuildable()
{
    ScopeLock lock{ &registry_lock() };
    auto& list = registry();

    if (m_registry_index >= list.size() || list[m_registry_index] != this)
        return; // не наш слот - реестр уже разобран

    const size_t last = list.size() - 1;
    if (m_registry_index != last)
    {
        list[m_registry_index] = list[last];
        list[m_registry_index]->m_registry_index = m_registry_index;
    }
    list.pop_back();
    m_registry_index = not_registered;
}

void renderer_rebuildable::release_all()
{
    // Снимок: renderer_release() ничего не создаёт и не удаляет, но брать блок
    // на всё время обхода нельзя - внутри может понадобиться сам реестр.
    xr_vector<renderer_rebuildable*> snapshot;
    {
        ScopeLock lock{ &registry_lock() };
        snapshot = registry();
    }

    for (renderer_rebuildable* holder : snapshot)
        holder->renderer_release();

    DiagMsg("~ renderer rebuildable: released %u object(s)", u32(snapshot.size()));
}

void renderer_rebuildable::release_at_exit()
{
    xr_vector<renderer_rebuildable*> snapshot;
    {
        ScopeLock lock{ &registry_lock() };
        snapshot = registry();
    }
    u32 n = 0;
    for (renderer_rebuildable* holder : snapshot)
    {
        const char* name = holder->renderer_name();
        if (!name)
            continue;
        if (n < 16)
            Msg("! renderer rebuildable alive at exit: %s", name);
        ++n;
        holder->renderer_release();
    }
    if (n)
        Msg("! renderer rebuildable: %u named object(s) alive at exit - released (holders not deleted by the game)", n);
}

void renderer_rebuildable::rebuild_all()
{
    xr_vector<renderer_rebuildable*> snapshot;
    {
        ScopeLock lock{ &registry_lock() };
        snapshot = registry();
    }

    for (renderer_rebuildable* holder : snapshot)
        holder->renderer_rebuild();

    DiagMsg("~ renderer rebuildable: rebuilt %u object(s)", u32(snapshot.size()));
}

u32 renderer_rebuildable::count()
{
    ScopeLock lock{ &registry_lock() };
    return u32(registry().size());
}
} // namespace xray::render::RENDER_NAMESPACE
