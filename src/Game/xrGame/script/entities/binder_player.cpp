// net1213 (G3.1c-7): игроковый контекст Lua-биндера - домен (актёр, player_context, db.actor игрока).
// net1244 (G1b.7): тела - binder_player::impl, регистрация в таблице механизма (binder_player::hooks) ниже.
#include "pch_script.h"
#include "binder_player.h"
#include "actor/Actor.h"
#include "mp/core/player_context.h" // net172
#include "actor/player_db_actor.h" // net172

namespace binder_player::impl
{
bool is_foreign_actor(CGameObject* owner) { return smart_cast<CActor*>(owner) && owner != Actor(); }
bool hold_world_update() { return player_db_actor::hold_world_binder_update(); }
void note_update(CGameObject* owner)
{
    if (owner->ID() != player_db_actor::world_actor_id())
        ++player_db_actor::g_player_binder_updates;
}
player_context* scope_enter(CGameObject* owner)
{
    if (CActor* actor = owner ? owner->cast_actor() : nullptr)
        return xr_new<player_context>(actor);
    return nullptr;
}
void scope_leave(player_context* ctx) { xr_delete(ctx); }
} // namespace binder_player::impl

static const bool s_binder_player_hooks = [] // net1244: регистрация тел в таблице механизма
{
    binder_player::hooks_t& h = binder_player::hooks;
    h.is_foreign_actor = &binder_player::impl::is_foreign_actor;
    h.hold_world_update = &binder_player::impl::hold_world_update;
    h.note_update = &binder_player::impl::note_update;
    h.scope_enter = &binder_player::impl::scope_enter;
    h.scope_leave = &binder_player::impl::scope_leave;
    return true;
}();
