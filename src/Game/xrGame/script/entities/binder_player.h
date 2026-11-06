#pragma once
// net1213 (G3.1c-7): игроковый контекст Lua-биндера (net172) без доменных типов. Биндер (механизм) открывает
// контекст игрока-владельца на время net_spawn/update/net_destroy; сам контекст (player_context, db.actor игрока) -
// домен: тела - binder_player.cpp (DOMAIN в game_layers.py).
class CGameObject;
class player_context;

class binder_player_scope
{
public:
    explicit binder_player_scope(CGameObject* owner); // владелец - актёр: db.actor = он на время области
    ~binder_player_scope();
    binder_player_scope(const binder_player_scope&) = delete;
    binder_player_scope& operator=(const binder_player_scope&) = delete;
    bool active() const { return m_ctx != nullptr; }

private:
    player_context* m_ctx = nullptr;
};

namespace binder_player
{
bool is_foreign_actor(CGameObject* owner); // одиночная/listen: актёр, но не локальный игрок - биндер не создаётся
bool hold_world_update(); // net208: мир ждёт A-Life-актёра
void note_update(CGameObject* owner); // счётчик апдейтов биндеров игроков (не мирового актёра)
} // namespace binder_player
