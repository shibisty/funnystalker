#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API
// net1182 (G2, game_plan.md правило 2): игрок для механизмов - без класса CActor (домен).
//
// Механизмам (память ИИ, монстры, эффекторы, инвентарь, уровень) от игрока нужно немного: кто он как живая сущность
// (позиция, жив ли, ID, callback, инвентарь через CInventoryOwner, память через visual_memory()), его камеры и пара
// действий. Всё это даёт CEntityAlive плюс маленький интерфейс IPlayer; CActor его реализует и регистрируется здесь
// при спавне. «Это игрок?» - IsPlayer() по CLSID, без smart_cast к классу.
#include "entities/clsid_game.h"
#include "Engine/xrEngine/xr_object.h" // IGameObject, GetClassId

class CEntityAlive;
class CCameraManager;
class CCameraBase;
class CHolderCustom;

struct IPlayer
{
    virtual CCameraManager& player_cameras() = 0; // эффекторы камеры и постобработки
    virtual CCameraBase* player_camera() = 0; // активная камера (позиция/направление взгляда)
    virtual bool player_use_holder(CHolderCustom* holder, bool force) = 0; // сесть в/выйти из держателя
    virtual void player_lock_accel(u32 ms) = 0; // запрет бега на время (удар монстра)
    virtual void player_set_torso(float yaw, float pitch) = 0; // поворот торса за камерой держателя (машина, пулемёт)
    virtual float player_hit_probability() = 0; // вероятность попадания по игроку от сложности (баллистика)
    // net1211 (G3.1c-5): худ предметов, физика персонажа
    virtual bool player_hud_view() const = 0; // вид от первого лица (худ рук)
    virtual CHolderCustom* player_holder() = 0; // машина/пулемёт, в котором сидит
    virtual bool player_any_move() = 0; // движется (для idle_moving худа)
    // net1211: сиды разброса/зума для синхронизации действий инвентаря (GE_INV_ACTION)
    virtual s32 player_zoom_seed() = 0;
    virtual s32 player_shot_seed() = 0;
    virtual void player_new_zoom_seed() = 0;
    virtual void player_new_shot_seed() = 0;

protected:
    ~IPlayer() = default;
};

// Текущий игрок этого процесса (как g_actor: ставится в net_Spawn актёра, снимается в net_Destroy). Может быть nullptr -
// до спавна, на выделенном сервере, после смерти с выгрузкой.
XRGAMEPLAY_API CEntityAlive* Player();
IPlayer* PlayerIf();
XRGAMEPLAY_API void PlayerSet(CEntityAlive* entity, IPlayer* iface); // зовёт только CActor
XRGAMEPLAY_API IPlayer* AsPlayer(IGameObject* o); // net1211: любой актёр (и удалённый в MP) как IPlayer, иначе nullptr

// net1212: по интерфейсу, не по CLSID - у актёра GetClassId() бывает не CLSID_OBJECT_ACTOR (вылет net1211)
inline bool IsPlayer(const IGameObject* o) { return AsPlayer(const_cast<IGameObject*>(o)) != nullptr; }
