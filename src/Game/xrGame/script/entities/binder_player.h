#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net1213 (G3.1c-7): игроковый контекст Lua-биндера (net172) без доменных типов. Биндер (механизм) открывает
// контекст игрока-владельца на время net_spawn/update/net_destroy; сам контекст (player_context, db.actor игрока) -
// домен: тела - binder_player.cpp (DOMAIN в game_layers.py).
// net1244 (G1b.7): для DLL xrGameplay - через таблицу hooks (экземпляр - механизм objects/base/domain_hooks.cpp,
// заполняет binder_player.cpp при загрузке модуля); область - inline над scope_enter/scope_leave.
class CGameObject;
class player_context;

namespace binder_player
{
bool is_foreign_actor(CGameObject* owner); // одиночная/listen: актёр, но не локальный игрок - биндер не создаётся
bool hold_world_update(); // net208: мир ждёт A-Life-актёра
void note_update(CGameObject* owner); // счётчик апдейтов биндеров игроков (не мирового актёра)
player_context* scope_enter(CGameObject* owner); // net1244: контекст игрока-владельца (nullptr - не актёр)
void scope_leave(player_context* ctx);

struct hooks_t
{
    bool (*is_foreign_actor)(CGameObject* owner){};
    bool (*hold_world_update)(){};
    void (*note_update)(CGameObject* owner){};
    player_context* (*scope_enter)(CGameObject* owner){};
    void (*scope_leave)(player_context* ctx){};
};
extern XRGAMEPLAY_DATA hooks_t hooks;

inline bool is_foreign_actor(CGameObject* owner) { return hooks.is_foreign_actor(owner); }
inline bool hold_world_update() { return hooks.hold_world_update(); }
inline void note_update(CGameObject* owner) { hooks.note_update(owner); }
inline player_context* scope_enter(CGameObject* owner) { return hooks.scope_enter(owner); }
inline void scope_leave(player_context* ctx) { hooks.scope_leave(ctx); }
} // namespace binder_player

class binder_player_scope
{
public:
    explicit binder_player_scope(CGameObject* owner) : m_ctx(binder_player::scope_enter(owner)) {} // актёр: db.actor
    ~binder_player_scope() { binder_player::scope_leave(m_ctx); }
    binder_player_scope(const binder_player_scope&) = delete;
    binder_player_scope& operator=(const binder_player_scope&) = delete;
    bool active() const { return m_ctx != nullptr; }

private:
    player_context* m_ctx = nullptr;
};
