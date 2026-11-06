// net1213 (G3.1c-7): игроковый контекст Lua-биндера - домен (актёр, player_context, db.actor игрока).
#include "pch_script.h"
#include "binder_player.h"
#include "actor/Actor.h"
#include "mp/core/player_context.h" // net172
#include "actor/player_db_actor.h" // net172

binder_player_scope::binder_player_scope(CGameObject* owner)
{
    if (CActor* actor = owner ? owner->cast_actor() : nullptr)
        m_ctx = xr_new<player_context>(actor);
}

binder_player_scope::~binder_player_scope() { xr_delete(m_ctx); }

namespace binder_player
{
bool is_foreign_actor(CGameObject* owner) { return smart_cast<CActor*>(owner) && owner != Actor(); }
bool hold_world_update() { return player_db_actor::hold_world_binder_update(); }
void note_update(CGameObject* owner)
{
    if (owner->ID() != player_db_actor::world_actor_id())
        ++player_db_actor::g_player_binder_updates;
}
} // namespace binder_player
