// net1243 (G1b.5): таблицы корней композиции домена. Механизм (будущая DLL xrGameplay) зовёт функции level_game,
// world_sound_net, entity_relations, inventory_ui, eatable_item_net; их тела - в домене. Чтобы механизм не
// линковался с доменом (tools/deps/gameplay_link.py), он владеет только таблицами указателей (здесь, нулевые до
// загрузки модуля), а домен заполняет их статическими регистраторами в своих .cpp.
#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "level/level_game.h"
#include "objects/base/world_sound_net.h"
#include "objects/base/entity_relations.h"
#include "inventory/inventory_ui.h"
#include "inventory/eatable_item_net.h"
#include "script/entities/binder_player.h" // net1244
#include "inventory/InventoryOwner.h" // net1245
#include "alife/alife_registry_factory.h" // net1247
#include "entities/object_factory.h" // net1248
#include "mp/diag/census.h" // net1249
#include "alife/player_profile_hooks.h" // net1276

XRGAMEPLAY_DATA level_game::hooks_t level_game::hooks{};
XRGAMEPLAY_DATA world_sound_net::hooks_t world_sound_net::hooks{};
XRGAMEPLAY_DATA entity_relations::hooks_t entity_relations::hooks{};
XRGAMEPLAY_DATA inventory_ui::hooks_t inventory_ui::hooks{};
XRGAMEPLAY_DATA eatable_item_net::hooks_t eatable_item_net::hooks{};
XRGAMEPLAY_DATA binder_player::hooks_t binder_player::hooks{}; // net1244
XRGAMEPLAY_DATA inventory_owner_hooks_t inventory_owner_hooks{}; // net1245

// net1246 (G1b.12): свободные функции, объявленные для механизмов, - вызов домена через level_game::hooks
XRGAMEPLAY_API CUIGameCustom* CurrentGameUI() { return level_game::hooks.current_game_ui ? level_game::hooks.current_game_ui() : nullptr; }
XRGAMEPLAY_API void SetActorVisibility(u16 who, float value) { level_game::hooks.set_actor_visibility(who, value); }
void sdk_observe_tick() { level_game::hooks.sdk_observe_tick(); }
XRGAMEPLAY_API void rebind_after_visual_change(CGameObject* object) { level_game::hooks.rebind_after_visual_change(object); }
XRGAMEPLAY_DATA alife_registries::hooks_t alife_registries::hooks{}; // net1247
XRGAMEPLAY_DATA object_factory_hooks_t object_factory_hooks{}; // net1248
XRGAMEPLAY_DATA player_profile_hooks::hooks_t player_profile_hooks::hooks{}; // net1276
#if XR_DIAG
XRGAMEPLAY_DATA mp::diag::census::hooks_t mp::diag::census::hooks{}; // net1249
#endif
