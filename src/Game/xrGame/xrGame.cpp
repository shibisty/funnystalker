////////////////////////////////////////////////////////////////////////////
//	Module 		: xrGame.cpp
//	Created 	: 07.01.2001
//  Modified 	: 27.05.2004
//	Author		: Aleksandr Maksimchuk and Oles' Shyshkovtsov
//	Description : Defines the entry point for the DLL application.
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "xrGame.h"
#include "objects/base/visual_rebind.h"

#include "level/GamePersistent.h"
#include "object_factory.h"

#include "Engine/xrEngine/xr_level_controller.h"
#include "Engine/xrEngine/profiler.h"

#include "Engine/UI/xrUI/XML/xrUIXmlParser.h"
#include "Engine/UI/xrUI/ui_styles.h"
#include "Engine/UI/xrUI/html/html_ui.h" // net990: интерфейс игрока - движку
#include "Engine/xrEngine/IUserInterface.h"

// Для экспорта постановки: спавн через alife, очередь действий и проверка
// анимации по скелету объекта.
#include "ai/ai_space.h"
#include "alife/alife_simulator.h"
#include "level/Level.h"
#include "script/game_object/script_game_object.h"
#include "script/game_object/script_game_object_impl.h" // CScriptGameObject::object() живёт здесь
#include "script/actions/script_entity_action.h"
#include "Game/xrGame/entities/xrServer_Objects_ALife.h"
#include "Game/xrGame/entities/character_info.h" // net396: проверка профиля до спавна
#include "Game/xrGame/entities/xrMessages.h" // net87: M_SDK_EDIT
#include "Core/xrCore/net/NET_Messages.h"    // net87: net_flags
#include "server/xrServer.h"                    // net87: рассылка правок клиентам
#include "Engine/xrEngine/SdkCamera.h"          // net91: лампы SDK у клиента
#include "Engine/xrEngine/api/render/KinematicsAnimated.h"
#include "inventory/Inventory.h"
#include "inventory/inventory_item.h"
#include "script/entities/script_entity.h"
#include "ai/stalker/ai_stalker.h"
#include "ai/object_handler/object_handler.h"       // руки сталкера: «ничего не делать»
#include "ai/monsters/common/ai_monster_space.h"    // MonsterSpace::eObjectActionIdle
#include "ai/stalker/stalker_animation_manager.h"
#include "ai/stalker/stalker_movement_manager_smart_cover.h"
#include "ai/monsters/common/CustomMonster.h"
#include "objects/base/EntityCondition.h"
#include "objects/base/entity_alive.h"

// Для постановки: инвентарь NPC, его здоровье, руки и реплики.
#include "inventory/InventoryOwner.h"
#include "alife/alife_simulator.h"

// Для перетаскивания: три разных способа переставить объект и серверная копия.
#include "actor/Actor.h"
#include "objects/physics/PhysicsShellHolder.h"
#include "physics/character/CharacterPhysicsSupport.h"   // in_ChangeVisual при смене визуала

#include "Engine/xrEngine/api/render/Kinematics.h"   // CBoneInstance, LL_GetBoneInstance
#include "ai/sight/sight_manager.h"                 // sight().setup при повороте живого
#include "ai/sight/sight_action.h"
#include "Core/xrCore/Animation/Bone.hpp"       // bctCustom
#include <cmath>                           // std::sin для движения челюсти
#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "physics/character/PHMovementControl.h" // усыпить тело персонажа, пока он в руке
#include "ai/movement/movement_manager.h"
#include "ai/movement/movement_manager_space.h"
#include "ai/movement/detail_path_manager.h"
#include "ai/movement/restricted_object.h"        // accessible / accessible_nearest для точки подхода
#include "ai/object_handler/object_handler_planner.h"    // диагностика «в руки»: цель и план рук
#include "ai/movement/detail_path_manager_space.h"
#include "alife/alife_object_registry.h"

#include "Core/xrCore/cdb/xr_collide_defs.h"
#include "Engine/xrEngine/api/render/DrawUtils.h"

// Для осмотра оружия: нужно знать, не занята ли вторая рука детектором.
#include "items/hud/player_hud.h"
#include "inventory/attachable_item.h" // масштаб того, что персонаж держит в руках

// Для горячей клавиши осмотра: клавиатуру читает движок, а не хост.
#include "Engine/xrEngine/xr_input.h"
#include "Engine/xrEngine/XR_IOConsole.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

xrGameModule xrGame;

bool __cdecl xrGameUICursorVisible()
{
    return GetUICursor().IsVisible();
}

bool __cdecl xrGameActorReady()
{
    // Deliberately NOT Actor(): it opens with
    //     R_ASSERT2(GameID() == eGameIDSingle, ...)
    // and GameID() is Game().Type(), which dereferences the game object. Before
    // a level exists there is none, so merely asking "is the actor ready?" would
    // fault on a null read. g_actor is the same pointer Actor() returns, set in
    // CActor::net_Spawn and cleared on destroy, and reading it is always safe.
    return g_pGameLevel != nullptr && g_actor != nullptr;
}

bool __cdecl xrGameActorGetPosition(float* out3)
{
    if (!out3 || !xrGameActorReady())
        return false;

    const Fvector& p = g_actor->Position();
    out3[0] = p.x;
    out3[1] = p.y;
    out3[2] = p.z;
    return true;
}

bool __cdecl xrGameActorSetPosition(float x, float y, float z)
{
    if (!xrGameActorReady())
        return false;

    // ForceTransform, not a raw XFORM assignment: it moves the physics shell
    // with the object, which is what CScriptGameObject::SetActorPosition does.
    // Writing XFORM directly leaves the collision body behind.
    Fmatrix transform = g_actor->XFORM();
    transform.c.set(x, y, z);
    g_actor->ForceTransform(transform);
    return true;
}

bool __cdecl xrGameActorGetDirection(float* outHeading)
{
    if (!outHeading || !xrGameActorReady())
        return false;

    // The same value xrGameActorSetDirection() writes, so a host can save a
    // viewpoint and restore it exactly. Reading XFORM instead would give the
    // body's yaw, which lags the camera and is not what Set() takes.
    *outHeading = g_actor->cam_Active()->yaw;
    return true;
}

bool __cdecl xrGameActorThirdPerson(bool on)
{
    if (!xrGameActorReady())
        return false;

    // CActor::HUDview() is `cam_active == eacFirstEye`, and Actor::UpdateCL
    // does `setVisible(!HUDview())`. So the switch that shows the actor's model
    // is the same one that puts away the first-person weapon - one call, both
    // effects, which is exactly what a camera flying away from him wants.
    g_actor->cam_Set(on ? eacLookAt : eacFirstEye);
    return true;
}

bool __cdecl xrGameActorGetHealth(float* outCurrent, float* outMax)
{
    if (!xrGameActorReady())
        return false;

    if (outCurrent)
        *outCurrent = g_actor->GetfHealth();
    if (outMax)
        *outMax = g_actor->GetMaxHealth();
    return true;
}

bool __cdecl xrGameActorSetHealth(float current, float maximum)
{
    if (!xrGameActorReady())
        return false;

    // Max first: SetfHealth clamps against it, so raising health without
    // raising the ceiling first would silently do nothing.
    if (maximum > 0.0f)
        g_actor->SetMaxHealth(maximum);
    if (current > 0.0f)
        g_actor->SetfHealth(current);
    return true;
}

u32 __cdecl xrGameActorInventory(pstr buffer, u32 size)
{
    if (!xrGameActorReady())
        return 0;

    // Every shared_str here goes through c_str(), which is `p_ ? p_->value :
    // nullptr` - appending that null to an xr_string is undefined, and an empty
    // name is normal, not exceptional.
    const auto text = [](const shared_str& value) -> pcstr
    {
        return value.c_str() ? value.c_str() : "";
    };

    xr_string out;
    for (auto* item : g_actor->inventory().m_all)
    {
        if (!item)
            continue;

        CGameObject& object = item->object();
        string64 id;
        xr_sprintf(id, sizeof id, "%d", object.ID());

        out += id;
        out += "\t";
        out += text(object.cNameSect());
        out += "\t";
        // The readable name when the item has one: a list of raw sections is
        // hard to scan against what the player sees in the inventory.
        out += text(object.cName());
        out += "\n";
    }

    const u32 needed = static_cast<u32>(out.size());
    if (buffer && size)
    {
        const u32 count = needed < (size - 1) ? needed : (size - 1);
        std::memcpy(buffer, out.data(), count);
        buffer[count] = 0;
    }
    return needed;
}

// Существует ли модель. Проверять ОБЯЗАТЕЛЬНО до смены визуала:
// CModelPool::Instance_Load заканчивает отсутствующую модель через
// xrDebug::Fatal, а не нулём, так что опечатка в списке хоста уронила бы
// движок целиком. Ищем в тех же двух корнях, что и сам пул.
bool SdkVisualExists(pcstr visual)
{
    string_path found;
    string_path name;
    xr_strcpy(name, sizeof name, visual);
    if (!strext(name))
        xr_strcat(name, sizeof name, ".ogf");

    return FS.exist(name) || FS.exist(found, "$level$", name)
        || FS.exist(found, "$game_meshes$", name);
}

// net87: смена модели - такая же правка SDK, как перенос, и по сети сама не
// ходит: GE_CHANGE_VISUAL правит только серверную сущность и никому не
// рассылается. Определение - рядом с остальным каналом правок, ниже по файлу;
// объявление здесь в том же безымянном пространстве, иначе это будут две разные
// функции, и линковщик не найдёт вторую.
namespace
{
void SdkNetVisualChanged(CGameObject* object, pcstr visual);
}

bool __cdecl xrGameActorSetVisual(pcstr visual)
{
    if (!visual || !*visual || !xrGameActorReady())
        return false;

    if (!SdkVisualExists(visual))
        return false;

    // ChangeVisual(), not cNameVisual_set(): the actor caches bone ids for the
    // head, eyes, neck, spine and both weapon hands, owns a physics shell built
    // from the old skeleton and has items attached to its bones. CActor::
    // OnChangeVisual rebuilds all of that, and ChangeVisual additionally
    // restarts the animation and recalculates the bones. It is the path the
    // game itself uses when an outfit is put on (CustomOutfit.cpp:333).
    g_actor->ChangeVisual(visual);
    SdkNetVisualChanged(g_actor, visual); // net87
    return true;
}

namespace
{
// Ролик осмотра называется по-разному у разных стволов и в разных состояниях:
// anm_bore, anm_bore_empty у пистолета без патрона, anm_bore_g и anm_bore_w_gl
// у подствольника, anm_bore_0/1/2 у обреза. Выбор делают перегрузки
// PlayAnimBore, и повторять их разбор здесь значило бы держать вторую копию
// чужой логики, которая разойдётся с оригиналом при первой же правке. Вопрос,
// на который нам надо ответить, проще: объявлен ли у этой hud-секции хоть один
// anm_bore* вообще.
bool SdkHasBoreMotion(const shared_str& hud_section)
{
    if (!hud_section.size() || !pSettings->section_exist(hud_section))
        return false;

    for (const auto& [name, value] : pSettings->r_section(hud_section).Data)
    {
        if (0 == strncmp(name.c_str(), "anm_bore", sizeof("anm_bore") - 1))
            return true;
    }
    return false;
}

// Сторож для eBore. Это состояние закрывает конец анимации и больше никто;
// если ролик не завёлся, ствол остаётся в осмотре навсегда - ни повторного
// осмотра, ни авто-ролика игры через двадцать секунд. Так и случилось в
// первой версии, когда осмотр падал на запасной anim_idle: тот зациклен,
// motion_length у зациклённых возвращает ноль, и конца анимации не наступало.
u32 s_bore_deadline = 0;
} // namespace

bool __cdecl xrGameActorInspect()
{
    // Диагностика здесь не временная: у отказа несколько разных причин, и
    // снаружи они неразличимы - кнопка просто "не работает". Одна строка в
    // логе отвечает на это сразу.
    if (!xrGameActorReady())
    {
        SdkTrace("~ sdk inspect: no actor");
        return false;
    }

    // Та самая анимация, которую игра сама заводит после двадцати секунд покоя:
    // состояние eBore, ролик anm_bore, свой звук и возврат в eIdle по концу.
    // У каждого ствола она своя, и это готовый "осмотр оружия" - его не нужно
    // придумывать, нужно только перестать ждать двадцать секунд.
    CHudItem* item = smart_cast<CHudItem*>(g_actor->inventory().ActiveItem());
    if (!item)
    {
        SdkTrace("~ sdk inspect: no active hud item");
        return false;
    }

    // Условия из CWeapon::UpdateCL, кроме таймера: он и есть то, что мы
    // обходим. Без них ролик влезет посреди перезарядки или смены оружия и
    // оборвёт её на середине.
    if (item->GetState() != CHUDState::eIdle || item->GetNextState() != item->GetState()
        || item->IsPending())
    {
        SdkTrace("~ sdk inspect: busy (state=%u next=%u pending=%d)", item->GetState(),
            item->GetNextState(), item->IsPending() ? 1 : 0);
        return false;
    }

    // AllowBore() не спрашиваем: он protected, а переопределён ровно один раз -
    // у РПГ-7, где требует патрон в стволе. Пустую трубу теперь тоже можно
    // осмотреть, и для съёмки это скорее плюс.
    if (CWeapon* weapon = smart_cast<CWeapon*>(item))
    {
        if (weapon->IsZoomed())
        {
            SdkTrace("~ sdk inspect: zoomed");
            return false;
        }
    }

    // Вторая рука с детектором: у такой связки свой набор роликов,
    // и anm_bore в нём обычно нет - игра тоже его там не заводит.
    if (g_player_hud && g_player_hud->attached_item(1) != nullptr)
    {
        SdkTrace("~ sdk inspect: second hand busy");
        return false;
    }

    // Главная проверка, и она же ответ на вопрос "почему в Тени Чернобыля
    // ничего не происходит": ролика осмотра там нет вовсе. Ни в конфигах
    // оружия, ни в самих hud-моделях - в wpn_ak74u_hud.ogf лежат только
    // idle, idle_aim и idle_sprint. Осмотр появился в Чистом небе и Зове
    // Припяти, где anm_bore прописан у каждого ствола.
    //
    // Отказ здесь обязателен, а не желателен. PlayAnimBore при отсутствии
    // anm_bore уходит на запасной anim_idle, тот зациклен, время его
    // проигрыша движок считает нулевым - и оружие остаётся в eBore навсегда.
    if (!SdkHasBoreMotion(item->HudSection()))
    {
        SdkTrace("~ sdk inspect: [%s] has no anm_bore - this resource set has no inspect animation",
            item->HudSection().c_str());
        return false;
    }

    SdkTrace("~ sdk inspect: playing bore for [%s]", item->HudSection().c_str());
    item->SwitchState(CHUDState::eBore);
    item->ResetSubStateTime();
    s_bore_deadline = Device.dwTimeGlobal + 5000;
    return true;
}

bool __cdecl xrGameActorSetDirection(float heading)
{
    if (!xrGameActorReady())
        return false;

    g_actor->cam_Active()->Set(heading, 0.0f, 0.0f);
    return true;
}

// --- staging (scripted NPC) ------------------------------------------------
//
// The engine already owns a complete system for staged scenes: CScriptEntity
// takes control away from the AI, and CScriptEntityAction composes a movement,
// a watch target and an animation into one queued step. It has been there since
// 2004 and is fully exported to Lua; what it never had is a way in from outside
// the script engine. These exports are that way in.
//
// Everything is validated before it reaches the engine, because the interesting
// failures here are fatal rather than recoverable: an unknown section dies in
// the object factory, an unknown animation in CKinematicsAnimated::ID_Cycle.

namespace
{
CScriptGameObject* SdkFindObject(u32 id)
{
    if (!g_pGameLevel)
        return nullptr;

    auto* object = smart_cast<CGameObject*>(Level().Objects.net_Find(static_cast<u16>(id)));
    return object ? object->lua_game_object() : nullptr;
}
} // namespace

u32 __cdecl xrGameSpawnNpc(pcstr section, float x, float y, float z)
{
    if (!section || !*section || !xrGameActorReady() || !ai().get_alife())
        return u32(-1);

    if (!pSettings->section_exist(section))
        return u32(-1);

    // net396: профиль сталкера проверяется до spawn_item - битый профиль
    // (default_freedom в ванильном ЗП) валил игру в CCharacterInfo::load_shared.
    if (pSettings->line_exist(section, "character_profile"))
    {
        const shared_str profile = pSettings->r_string(section, "character_profile");
        if (pcstr problem = CCharacterInfo::ProfileProblem(profile))
        {
            Msg("! [sdk] spawn refused: [%s] character_profile [%s]: %s", section, profile.c_str(), problem);
            return u32(-1);
        }
    }

    Fvector position;
    position.set(x, y, z);

    // ai().alife() hands out a const reference and spawn_item is not const.
    // The script binding solves it the same way (alife_simulator_script.cpp:33)
    // - the simulator is a process-wide singleton and the constness is an
    // accessor's habit, not a promise about the object.
    auto& alife = *const_cast<CALifeSimulator*>(ai().get_alife());

    // The actor's navigation node, not one looked up from the requested point:
    // that lookup can fail, and a staged NPC is placed near the camera anyway.
    CSE_Abstract* entity = alife.spawn_item(section, position,
        g_actor->ai_location().level_vertex_id(), g_actor->ai_location().game_vertex_id(),
        ALife::_OBJECT_ID(-1));
    return entity ? entity->ID : u32(-1);
}

namespace
{
// Two different animation channels live behind one word "NPC", and picking the
// wrong one is exactly why staged stalkers used to ignore every command.
//
// A monster plays what CScriptEntity puts into the action queue: ProcessScripts
// calls bfScriptAnimation, which does LL_PlayCycle straight on the skeleton.
//
// A stalker never gets there. CCustomMonster::UpdateCL does not call
// CScriptEntity::UpdateCL, and CStalkerAnimationManager recomputes global/torso/
// legs every frame from the movement and mental state, so anything played
// underneath it is overwritten within the frame. Stalkers have their own queue
// for this - add_script_animation - and it is the only channel the animation
// manager will not fight.
CAI_Stalker* SdkAsStalker(CScriptGameObject* object)
{
    return object ? smart_cast<CAI_Stalker*>(&object->object()) : nullptr;
}

CScriptEntity* SdkAsScriptEntity(CScriptGameObject* object)
{
    return object ? smart_cast<CScriptEntity*>(&object->object()) : nullptr;
}
} // namespace

bool __cdecl xrGameNpcScriptControl(u32 id, bool on)
{
    CScriptGameObject* object = SdkFindObject(id);
    CScriptEntity* entity = SdkAsScriptEntity(object);
    if (!object || !entity)
        return false;

    CGameObject* game_object = smart_cast<CGameObject*>(&object->object());

    if (!on)
    {
        if (entity->GetScriptControl())
            entity->SetScriptControl(false, entity->GetScriptControlName());
        // Схема снова получает слово. Порядок: сначала снять контроль, потом
        // разбудить - иначе один апдейт схема и наш контроль спорят за позу.
        if (game_object)
            game_object->suspend_script_binder(false);
        SdkTrace("~ sdk control: [%u] release -> %s", id, entity->GetScriptControl() ? "STILL HELD" : "ok");
        return !entity->GetScriptControl();
    }

    // Order matters. The binder goes first: for anything a smart terrain has
    // given a job to, the binder is xr_motivator driving state_mgr, and it
    // reissues its own animation every update. Taking control while it is still
    // attached means two owners, and the scheme wins because it is louder.
    //
    // Раньше здесь стоял clear_script_binder() - удаление биндера насовсем.
    // Это делало взятие односторонним: вернуть персонажа его логике было
    // нельзя, потому что логики больше не существовало. А в Чистом небе ещё и
    // роняло схемы: Lua-сторона держит на биндер ссылки в db.storage и водит
    // ими уже мёртвый объект. Приостановка решает и то и другое - схема
    // молчит ровно столько, сколько персонаж у нас, и продолжает с того же
    // места, когда мы его отпускаем.
    if (game_object)
        game_object->suspend_script_binder(true);

    // Whoever held it before has to let go first: SetScriptControl refuses to
    // change hands directly and only logs "Invalid sequence of taking an entity
    // under script control", which is why the old take-over silently did
    // nothing on an NPC a scheme had already captured.
    if (entity->GetScriptControl())
        entity->SetScriptControl(false, entity->GetScriptControlName());

    // Some states (a burer mid-attack) deny capture outright. Nothing else uses
    // this flag, so clearing it here costs nothing and removes another silent
    // refusal.
    entity->set_script_capture(true);
    entity->SetScriptControl(true, "sdk");

    if (CAI_Stalker* stalker = SdkAsStalker(object))
        stalker->animation().clear_script_animations();

    // The caller gets the truth, not the intention.
    SdkTrace("~ sdk control: [%u] take -> %s (was '%s')", id,
        entity->GetScriptControl() ? "ok" : "REFUSED", entity->GetScriptControlName());
    return entity->GetScriptControl();
}

// What the object is doing right now, so the queue can be aimed rather than
// guessed at. One "key: value" per line.
u32 __cdecl xrGameNpcInfo(u32 id, pstr buffer, u32 size)
{
    CScriptGameObject* object = SdkFindObject(id);
    if (!object)
        return 0;

    CGameObject& game_object = object->object();
    CScriptEntity* entity = SdkAsScriptEntity(object);
    CAI_Stalker* stalker = SdkAsStalker(object);
    CEntityAlive* alive = smart_cast<CEntityAlive*>(&game_object);

    const auto text = [](const shared_str& value) -> pcstr
    { return value.c_str() ? value.c_str() : ""; };

    string4096 dump{};
    int written = 0;
    const auto add = [&](pcstr format, auto... args)
    {
        if (written < 0 || written >= int(sizeof dump) - 1)
            return;
        const int left = int(sizeof dump) - written;
        const int n = std::snprintf(dump + written, size_t(left), format, args...);
        written += (n > 0 && n < left) ? n : (n > 0 ? left - 1 : 0);
    };

    add("name: %s\n", text(game_object.cName()));
    add("section: %s\n", text(game_object.cNameSect()));
    add("visual: %s\n", text(game_object.cNameVisual()));
    add("kind: %s\n", stalker ? "stalker" : (smart_cast<CCustomMonster*>(&game_object) ? "monster" : "object"));
    add("alive: %s\n", (alive && alive->g_Alive()) ? "yes" : "no");
    if (alive)
        add("health: %.2f\n", alive->conditions().health());

    // A binder still attached means a Lua scheme is issuing orders every update;
    // that is the "task" to cancel, and taking over is what cancels it.
    add("lua binder: %s\n", game_object.GetScriptBinderObject() ? "attached" : "none");

    if (entity)
    {
        add("script control: %s\n", entity->GetScriptControl() ? "yes" : "no");
        add("controlled by: %s\n", entity->GetScriptControlName() ? entity->GetScriptControlName() : "");
        add("queued steps: %u\n", entity->GetActionCount());
    }

    if (stalker)
    {
        add("script animations: %u\n", u32(stalker->animation().script_animations().size()));
        // add_animation refuses outright in these two states, and used to do it
        // with nothing but a line in the log.
        add("in smart cover: %s\n", stalker->movement().current_params().cover() ? "yes" : "no");
        add("global selector: %s\n", stalker->animation().global_selector() ? "set (animations refused)" : "none");
    }

    const u32 length = u32(written) + 1;
    if (!buffer || size == 0)
        return length;

    xr_strcpy(buffer, size, dump);
    return length;
}

// Every cycle the object's visual actually carries, one per line. Read off the
// skeleton rather than a list in code: the set belongs to the model, and a dog's
// is nothing like a stalker's.
u32 __cdecl xrGameNpcAnimations(u32 id, pstr buffer, u32 size)
{
    CScriptGameObject* object = SdkFindObject(id);
    if (!object)
        return 0;

    auto* kinematics = smart_cast<IKinematicsAnimated*>(object->object().Visual());
    if (!kinematics)
        return 0;

    xr_vector<shared_str> names;
    for (u16 slot = 0; slot < kinematics->LL_MotionsSlotCount(); ++slot)
    {
        const accel_map* cycles = kinematics->LL_MotionsSlot(slot).cycle();
        if (!cycles)
            continue;
        for (const auto& entry : *cycles)
            if (entry.first.c_str())
                names.push_back(entry.first);
    }

    std::sort(names.begin(), names.end(),
        [](const shared_str& a, const shared_str& b) { return xr_strcmp(a.c_str(), b.c_str()) < 0; });
    names.erase(std::unique(names.begin(), names.end()), names.end());

    u32 length = 1;
    for (const shared_str& name : names)
        length += xr_strlen(name.c_str()) + 1;

    if (!buffer || size == 0)
        return length;

    buffer[0] = 0;
    u32 used = 0;
    for (const shared_str& name : names)
    {
        const u32 need = xr_strlen(name.c_str()) + 1;
        if (used + need + 1 >= size)
            break;
        xr_strcat(buffer, size, name.c_str());
        xr_strcat(buffer, size, "\n");
        used += need;
    }
    return length;
}

// Everyone alive within radius of the actor: id \t section \t name \t kind.
// Staging is not only about what we spawned - half the point is to borrow
// someone the level already placed.
u32 __cdecl xrGameNpcNearby(float radius, pstr buffer, u32 size)
{
    if (!xrGameActorReady())
        return 0;

    const Fvector& from = g_actor->Position();
    const float limit = radius > 0.f ? radius * radius : flt_max;

    string4096 dump{};
    int written = 0;

    for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
    {
        auto* game_object = smart_cast<CGameObject*>(Level().Objects.o_get_by_iterator(i));
        // Актёра пропускаем по id: приводить g_actor лишний раз незачем.
        if (!game_object || game_object->ID() == g_actor->ID())
            continue;

        CEntityAlive* alive = smart_cast<CEntityAlive*>(game_object);
        if (!alive || !alive->g_Alive())
            continue;

        if (from.distance_to_sqr(game_object->Position()) > limit)
            continue;

        const auto text = [](const shared_str& value) -> pcstr
        { return value.c_str() ? value.c_str() : ""; };

        const int left = int(sizeof dump) - written;
        if (left < 2)
            break;
        // Строка длиннее, чем была: списку нужны имя, группировка и ранг, а не
        // одно только «stalker». Раньше десять сталкеров в списке выглядели
        // десятью одинаковыми строками, и выбрать среди них было нечего.
        CAI_Stalker* who = smart_cast<CAI_Stalker*>(game_object);

        // Группировку и ранг спрашиваем ТОЛЬКО у сталкера и только когда индекс
        // задан. Это причина вылета, который я сюда и принёс: id() переводит
        // индекс в строку через CIni_IdToIndex::IndexToId, а тот при неизвестном
        // индексе не возвращает пустоту, а падает с Fatal. Индекс не задан у
        // всего, что живо, но персонажем не является - у зомбированных
        // болванок, у служебных сущностей, у части монстров с инвентарём, - и
        // одного такого объекта в радиусе хватало, чтобы уронить движок.
        pcstr community = "";
        pcstr rank = "";
        if (who)
        {
            const CCharacterInfo& info = who->CharacterInfo();
            if (info.Community().index() != NO_COMMUNITY_INDEX)
                community = info.Community().id().c_str();
            if (info.Rank().index() >= 0)   // у ранга своего «нет значения» нет, только -1
                rank = info.Rank().id().c_str();
        }

        const int added = std::snprintf(dump + written, size_t(left),
            "%u\t%s\t%s\t%s\t%s\t%s\t%.2f\t%.1f\n",
            u32(game_object->ID()), text(game_object->cNameSect()), text(game_object->cName()),
            who ? "stalker" : "monster", community ? community : "", rank ? rank : "",
            alive->GetfHealth(), from.distance_to(game_object->Position()));
        if (added <= 0 || added >= left)
            break;
        written += added;
    }

    const u32 length = u32(written) + 1;
    if (!buffer || size == 0)
        return length;

    xr_strcpy(buffer, size, dump);
    return length;
}

bool __cdecl xrGameNpcHasAnimation(u32 id, pcstr animation)
{
    if (!animation || !*animation)
        return false;

    CScriptGameObject* object = SdkFindObject(id);
    if (!object)
        return false;

    auto* kinematics = smart_cast<IKinematicsAnimated*>(object->object().Visual());
    return kinematics && kinematics->LL_MotionID(animation).valid();
}

bool __cdecl xrGameNpcAction(u32 id, pcstr animation, const float* moveTo, const float* lookAt)
{
    CScriptGameObject* object = SdkFindObject(id);
    if (!object)
        return false;

    if (animation && *animation && !xrGameNpcHasAnimation(id, animation))
        return false;

    // Просьба идти отменяет закрепление: держать объект силой и одновременно
    // вести его по маршруту - взаимоисключающие намерения, и побеждало бы
    // закрепление, потому что оно накладывается последним, уже после ИИ.
    if (moveTo)
        xrGameObjectPin(id, false);

    CScriptEntityAction action;

    if (moveTo)
    {
        Fvector position;
        position.set(moveTo[0], moveTo[1], moveTo[2]);

        // Точку проверяем ПЕРЕД тем, как отдать её в очередь. ИИ ходит не по
        // миру, а по сетке проходимости, и произвольная точка на ней может
        // просто не существовать - на воздухе, в стене, за краем уровня.
        // Тогда CDetailPathManager::set_dest_position падает с «Old movement
        // destination is not accessible after changing restrictions», унося
        // движок с собой. Отказ здесь - это строка в логе, а не вылет.
        if (!ai().get_level_graph() || !ai().level_graph().valid_vertex_position(position))
        {
            SdkTrace("~ sdk npc action: [%u] %.2f %.2f %.2f is off the AI grid, refusing to walk",
                id, position.x, position.y, position.z);
            return false;
        }

        // Идём к УЗЛУ сетки, а не к точке рядом с ним. Точка в четырёх метрах
        // от актёра легко попадает в кусты или ящики; сталкер доходил до
        // ближайшего узла (лог: dist=6.4 и дальше ни шагу) и приказ не
        // завершался никогда. Узел - по определению достижим, и до него
        // персонаж доходит целиком.
        {
            const u32 vertex = ai().level_graph().vertex_id(position);
            if (ai().level_graph().valid_vertex_id(vertex))
                position = ai().level_graph().vertex_position(vertex);
        }

        action.m_tMovementAction.SetPosition(position);
        // Без этого персонаж останавливался, а не подходил: у CScriptMovementAction
        // тип движения по умолчанию eMovementTypeStand, и приказ с одной лишь
        // точкой читается как «стой здесь». Сталкер применяет тип как есть -
        // set_movement_type(m_tMovementType) в bfAssignMovement.
        action.m_tMovementAction.SetMovementType(MonsterSpace::eMovementTypeWalk);
        action.m_tMovementAction.m_bCompleted = false;
    }

    if (lookAt)
    {
        // lookAt - это ТОЧКА в мире (панель передаёт позицию камеры), а не
        // направление. Раньше её нормализовали как вектор и ставили
        // eSightTypeDirection: персонаж смотрел «из начала мира в сторону
        // камеры», то есть куда попало - подходил и отворачивался. Это и
        // читалось как «пошёл по своим делам». eSightTypePosition смотрит в
        // точку, куда бы персонаж ни шёл.
        Fvector point;
        point.set(lookAt[0], lookAt[1], lookAt[2]);
        action.m_tWatchAction.m_tWatchType = SightManager::eSightTypePosition;
        action.m_tWatchAction.m_tGoalType = CScriptWatchAction::eGoalTypeDirection;
        action.m_tWatchAction.m_tWatchVector = point;
        action.m_tWatchAction.m_bCompleted = false;
    }

    // Movement and gaze go through the action queue for everyone. The animation
    // does not: see the note above SdkAsStalker. For a stalker it goes into the
    // animation manager's own script queue, which is the only channel that
    // survives the manager's per-frame recompute.
    CAI_Stalker* stalker = SdkAsStalker(object);
    if (animation && *animation && !stalker)
    {
        action.m_tAnimationAction.SetAnimation(animation);
        action.m_tAnimationAction.m_bCompleted = false;
    }

    // Свой приказ - вместо очереди, а не в её хвост. ProcessScripts исполняет
    // только ПЕРВОЕ действие, а watch-действие с направлением не завершается
    // никогда (bfAssignWatch для eGoalTypeDirection не ставит m_bCompleted).
    // Всё, что схема оставила впереди, держало бы наш подход в очереди вечно:
    // персонаж останавливался и стоял.
    if (moveTo || lookAt)
        object->ResetActionQueue();

    // Сталкер идёт по маршруту в состоянии «свободен», как в схеме встречи
    // (xr_meet: state «walk» = anim.free): оружие на ремне, шаг спокойный.
    // По умолчанию у CScriptAnimationAction стоит eMentalStateDanger - подход
    // с автоматом наизготовку.
    if (stalker && moveTo)
        action.m_tAnimationAction.m_tMentalState = MonsterSpace::eMentalStateFree;

    if (moveTo || lookAt || !stalker)
        object->AddAction(&action, false);

    // Сталкер и тип пути. Очередь действий НЕ умеет переключить сталкера на
    // путь по сетке уровня: CScriptEntity::bfAssignMovement ставит целевой
    // тип пути ePathTypeLevelPath, а CAI_Stalker::bfAssignMovement следом
    // делает set_path_type(path_type()) - «целевой = текущий» - и затирает
    // его. Текущий у персонажа со схемы - патрульный (лог: path=2), и он
    // шёл дальше по своему маршруту с нашей точкой в кармане (dist росло
    // с 6.9 до 25.6). Единственное, что меняет ТЕКУЩИЙ тип пути - это
    // update(): m_current = m_target. Так его меняет и движок: скриптовые
    // set_path_type/set_dest_level_vertex_id из state_mgr пишут в цель, а
    // ближайший update() делает её текущей. Повторяем это здесь, один раз,
    // update(0) - тем же вызовом, каким сам сталкер обновляет движение вне
    // цикла (destroy_anim_mov_ctrl). Дальше очередь каждый тик копирует
    // «целевой = текущий», то есть уже level path, и приказ доходит.
    if (stalker && moveTo && stalker->g_Alive() && !stalker->movement().current_params().cover())
    {
        auto& mm = stalker->movement();
        const int wasPath = int(mm.path_type());
        const Fvector& destination = action.m_tMovementAction.m_tDestinationPosition;
        u32 vertex = ai().level_graph().vertex_id(destination);
        if (!mm.restrictions().accessible(vertex))
        {
            Fvector nearest;
            vertex = mm.restrictions().accessible_nearest(destination, nearest);
        }
        mm.target_params().cover_id("");                 // цель - не укрытие
        mm.set_desired_position(nullptr);                // не точка прошлой задачи
        mm.set_desired_direction(nullptr);
        mm.set_path_type(MovementManager::ePathTypeLevelPath);
        mm.set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
        mm.set_body_state(MonsterSpace::eBodyStateStand);
        mm.set_movement_type(MonsterSpace::eMovementTypeWalk);
        mm.set_mental_state(MonsterSpace::eMentalStateFree);
        mm.set_level_dest_vertex(vertex);
        mm.update(0);
        SdkTrace("~ sdk npc action: [%u] stalker path -> level (was %d), vertex=%u, now path=%d mtype=%d",
            id, wasPath, vertex, int(mm.path_type()), int(mm.movement_type()));
    }

    {
        CScriptEntity* entity = SdkAsScriptEntity(object);
        SdkTrace("~ sdk npc action: [%u] anim=%s move=%d look=%d control=%d",
            id, (animation && *animation) ? animation : "-", moveTo ? 1 : 0, lookAt ? 1 : 0,
            (entity && entity->GetScriptControl()) ? 1 : 0);
    }

    if (animation && *animation && stalker)
    {
        // add_animation refuses in these two states and says so only in the log.
        // Refusing here instead keeps the panel honest about what was queued.
        if (stalker->movement().current_params().cover() || stalker->animation().global_selector())
            return false;
        object->add_animation(animation, false, false);
    }

    return true;
}

bool __cdecl xrGameNpcClearActions(u32 id)
{
    CScriptGameObject* object = SdkFindObject(id);
    if (!object)
        return false;

    object->ResetActionQueue();
    if (CAI_Stalker* stalker = SdkAsStalker(object))
        stalker->animation().clear_script_animations();
    return true;
}

bool __cdecl xrGameNpcGetPosition(u32 id, float* out3)
{
    CScriptGameObject* object = SdkFindObject(id);
    if (!object || !out3)
        return false;

    const Fvector& position = object->object().Position();
    out3[0] = position.x;
    out3[1] = position.y;
    out3[2] = position.z;
    return true;
}

bool __cdecl xrGameNpcAlive(u32 id)
{
    return SdkFindObject(id) != nullptr;
}

// --- selection ------------------------------------------------------------
//
// Пикинг и подсветка выбранного объекта - первый кирпич редактора реального
// времени. Ничего нового изобретать не пришлось: луч строится обратной
// проекцией через Device.mInvFullTransform, стреляет им CObjectSpace::RayPick,
// а рисует CDUInterface, который рендер уже выставил в GEnv.DU.

namespace
{
u16 s_selected = u16(-1);

// Подсветка отдельно от выбора. Наведение мышью в списке - это ещё не выбор:
// человек ведёт курсор по строкам и хочет видеть, кто из них кто, не трогая
// того, с кем уже работает. Два разных состояния, два разных цвета.
u16 s_highlight = u16(-1);

CGameObject* SdkSelectedObject()
{
    if (s_selected == u16(-1) || !g_pGameLevel)
        return nullptr;
    return smart_cast<CGameObject*>(Level().Objects.net_Find(s_selected));
}
} // namespace

namespace
{
// Луч из точки вьюпорта. nx/ny нормированы 0..1 от левого верхнего угла.
// Обратная проекция вместо арифметики по FOV: у fFOV и fASPECT в этом движке
// свои соглашения, а матрица уже посчитана и врать не может.
bool SdkViewportRay(float nx, float ny, Fvector& origin, Fvector& direction)
{
    const float ndc_x = nx * 2.f - 1.f;
    const float ndc_y = 1.f - ny * 2.f;

    Fvector far_point;
    Device.mInvFullTransform.transform(origin, Fvector().set(ndc_x, ndc_y, 0.f));
    Device.mInvFullTransform.transform(far_point, Fvector().set(ndc_x, ndc_y, 1.f));

    direction.sub(far_point, origin);
    if (direction.magnitude() < EPS_S)
        return false;
    direction.normalize();
    return true;
}
} // namespace

bool __cdecl xrGamePick(float nx, float ny, u32* outId, float* outPos3)
{
    if (!g_pGameLevel)
        return false;

    Fvector near_point, direction;
    if (!SdkViewportRay(nx, ny, near_point, direction))
        return false;

    collide::rq_result result;
    if (!Level().ObjectSpace.RayPick(near_point, direction, 500.f, collide::rqtBoth, result, nullptr))
        return false;

    if (outPos3)
    {
        Fvector at;
        at.mad(near_point, direction, result.range);
        outPos3[0] = at.x;
        outPos3[1] = at.y;
        outPos3[2] = at.z;
    }

    // result.O пуст, когда луч попал в статическую геометрию уровня. Это не
    // неудача - место в мире мы всё равно узнали, просто выбирать там нечего.
    if (outId)
        *outId = result.O ? u32(result.O->ID()) : u32(-1);
    return true;
}

bool __cdecl xrGameSelect(u32 id)
{
    if (id == u32(-1))
    {
        s_selected = u16(-1);
        return true;
    }
    if (!g_pGameLevel || !Level().Objects.net_Find(static_cast<u16>(id)))
        return false;
    s_selected = static_cast<u16>(id);
    return true;
}

u32 __cdecl xrGameSelected()
{
    return SdkSelectedObject() ? u32(s_selected) : u32(-1);
}

// net130: скорость броска предметов из руки SDK, метров в секунду. Одна на всех
// независимо от массы. Регистрируется как g_sdk_throw_speed в
// console_commands.cpp, поэтому определение обязано лежать в ГЛОБАЛЬНОЙ области
// видимости: ниже по файлу всё завёрнуто в анонимные namespace, а у их членов
// внутреннее связывание - линковщик такую переменную из другого файла не видит
// ("неразрешенный внешний символ float g_sdk_throw_speed").
float g_sdk_throw_speed = 6.f;

namespace
{
// Состояние удержания объявлено ниже, вместе с остальным кодом правки, но
// нужно оно и здесь: пока предмет в руке, физику будить нельзя.
extern bool s_grab_hold;
} // namespace

namespace
{
// Курсор режима правки рисуется здесь же, но определён ниже: он читает
// состояние захвата, а оно объявляется вместе с остальным кодом правки.
void SdkDrawGrabCursor();
} // namespace

// Кого мы держим или кем командуем прямо сейчас. Это не заморозка блендов и не
// скриптовое управление - это запрет думать. У сталкера мозг работает по
// расписанию: он смотрит на очередь целей, выбирает врага, строит маршрут и
// каждый такт заново решает, куда ему идти. Пока мы держим его в руке или
// добиваемся от него поворота к камере, эти решения спорят с нашими, и спор
// видно как мерцание: кадр наш, кадр его.
//
// Живёт множество здесь, а читают его CAI_Stalker и CCustomMonster - по одной
// проверке в начале обновления.
xr_set<u16> s_held;

bool __cdecl xrGameSdkHeld(u16 id)
{
    return !s_held.empty() && s_held.find(id) != s_held.end();
}

void __cdecl xrGameSdkHold(u32 id, bool on)
{
    if (id == u32(-1))
        return;

    const u16 key = u16(id);
    if (on)
    {
        // Скриптового управления здесь больше НЕТ, и это откат моей же правки.
        //
        // xrGameNpcScriptControl(true) отцепляет скриптовый биндер - операция
        // односторонняя и по замыслу редкая. Делать её на каждый клик по строке
        // оказалось разрушительно: в Чистом небе схема xr_motivator, потеряв
        // биндер, падает при первой же попытке обработать нападение на игрока.
        // Тот самый вылет в CScriptBinderObjectWrapper::shedule_Update.
        //
        // Одалживание теперь делает ровно одно - останавливает мозг. Этого
        // хватает, чтобы персонаж замер и не спорил с нашим положением. А
        // очередь действий (повернуться, подойти) по-прежнему требует
        // скриптового управления, то есть кнопки «Взять под управление»: она
        // предупреждает о необратимости, и это честнее, чем делать то же самое
        // молча и ронять игру.
        s_held.insert(key);
        // Оружие убираем в руки «ничего не делать»: враждебный сталкер,
        // которого мы взяли, должен слушаться, а не стрелять. Отношение к
        // игроку при этом не трогаем - вернём управление, вернётся и вражда,
        // и это правильно: мы одолжили персонажа, а не переубедили его.
        if (CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(key)))
        {
            if (CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(object))
                stalker->set_goal(MonsterSpace::eObjectActionIdle);
        }
    }
    else
    {
        // Сначала отпускаем мозг, потом чистим очередь: иначе последний приказ
        // («смотреть на камеру») остаётся в ней и персонаж продолжает следить
        // за игроком, хотя его уже отпустили.
        s_held.erase(key);
        xrGameNpcClearActions(id);
    }
}

void __cdecl xrGameHighlight(u32 id)
{
    s_highlight = (id == u32(-1)) ? u16(-1) : u16(id);
}

void __cdecl xrGameSelectionRender()
{
    SdkDrawGrabCursor();

    // Подсвеченного рисуем первым и другим цветом - он менее важен, чем
    // выбранный, и не должен перекрывать его рамку.
    if (s_highlight != u16(-1) && GEnv.DU && g_pGameLevel)
    {
        if (CGameObject* hover = smart_cast<CGameObject*>(Level().Objects.net_Find(s_highlight)))
        {
            Fvector centre;
            hover->Center(centre);
            const float radius = hover->Radius();
            Fbox box;
            box.setb(centre, Fvector().set(radius, radius, radius));
            GEnv.DU->DrawSelectionBoxShaded(box, 0xFF60FF80);
        }
    }

    CGameObject* object = SdkSelectedObject();
    if (!object || !GEnv.DU)
        return;

    // Габарит по центру и радиусу, а не по боксу визуала: центр и радиус есть у
    // любого IGameObject, включая те, у которых визуала нет вовсе - рестрикторы,
    // зоны, точки перехода. Немного великоват, зато никогда не соврёт.
    Fvector center;
    object->Center(center);
    const float radius = object->Radius();

    Fbox box;
    box.setb(center, Fvector().set(radius, radius, radius));

    // Именно Shaded-вариант: обычный DrawSelectionBoxB рассчитывает, что шейдер
    // уже выставлен вызывающим, а весь код, который это делал, лежит под DEBUG.
    GEnv.DU->DrawSelectionBoxShaded(box, 0xFF40C0FF);

    // Оси. Шейдер уже стоит от вызова выше, так что дальше можно просто линиями.
    // Длина от габарита объекта: у ящика и у сталкера она должна читаться
    // одинаково, а не тонуть в одном и торчать на пол-экрана у другого.
    const float length = radius + 0.75f;
    GEnv.DU->DrawLine(center, Fvector().add(center, Fvector().set(length, 0.f, 0.f)), 0xFFFF4040);
    GEnv.DU->DrawLine(center, Fvector().add(center, Fvector().set(0.f, length, 0.f)), 0xFF40FF40);
    GEnv.DU->DrawLine(center, Fvector().add(center, Fvector().set(0.f, 0.f, length)), 0xFF4080FF);
}

// --- постановка: здоровье, инвентарь, руки, реплики -----------------------
//
// Всё это уже умеет CScriptGameObject - тот самый объект, которым оперируют
// игровые скрипты. Здесь не изобретается ничего нового, а только выносится
// наружу через C ABI, чтобы хосту не пришлось собирать строки Lua на каждый
// щелчок мыши: они компилируются заново при каждом вызове run_string, и на
// списке из сорока предметов это заметно.

// Живёт в alife_simulator_script.cpp и заголовка не имеет: там она нужна была
// только luabind'у. Объявляем здесь, а не заводим общий заголовок ради одной
// строки.
CSE_Abstract* CALifeSimulator__spawn_item2(CALifeSimulator* self, LPCSTR section,
    const Fvector& position, u32 level_vertex_id, GameGraph::_GRAPH_ID game_vertex_id,
    ALife::_OBJECT_ID id_parent);

namespace
{
CGameObject* SdkGameObject(u32 id)
{
    if (!g_pGameLevel)
        return nullptr;
    return smart_cast<CGameObject*>(Level().Objects.net_Find(static_cast<u16>(id)));
}

// Хозяин инвентаря по id - и NPC, и актёр. У монстров инвентаря нет вовсе.
//
// Обратного пути от CInventoryOwner к игровому объекту нет: это подмешиваемый
// класс, он про CGameObject ничего не знает и метода object() у него нет.
// Поэтому объект и владелец достаются по отдельности из одного указателя.
CInventoryOwner* SdkInventoryOwner(u32 id)
{
    return smart_cast<CInventoryOwner*>(SdkGameObject(id));
}

pcstr SdkText(const shared_str& value)
{
    return value.c_str() ? value.c_str() : "";
}

// Общий для актёра и NPC формат: id \t секция \t имя \t признак "в руках".
u32 SdkDumpInventory(CInventoryOwner* owner, pstr buffer, u32 size)
{
    xr_string out;
    const CInventoryItem* active = owner->inventory().ActiveItem();

    for (auto* item : owner->inventory().m_all)
    {
        if (!item)
            continue;

        CGameObject& object = item->object();
        string64 id;
        xr_sprintf(id, sizeof id, "%d", object.ID());

        out += id;
        out += "\t";
        out += SdkText(object.cNameSect());
        out += "\t";
        out += SdkText(object.cName());
        out += "\t";
        out += (item == active) ? "1" : "0";
        out += "\n";
    }

    const u32 needed = static_cast<u32>(out.size());
    if (buffer && size)
    {
        const u32 count = needed < (size - 1) ? needed : (size - 1);
        std::memcpy(buffer, out.data(), count);
        buffer[count] = 0;
    }
    return needed;
}
} // namespace

u32 __cdecl xrGameNpcInventory(u32 id, pstr buffer, u32 size)
{
    CInventoryOwner* owner = SdkInventoryOwner(id);
    return owner ? SdkDumpInventory(owner, buffer, size) : 0;
}

bool __cdecl xrGameNpcSetHealth(u32 id, float health)
{
    // Через CEntity::SetfHealth, а не CScriptGameObject::SetHealth. Второе
    // только выглядит установкой: BIND_FUNCTION01 связывает его с
    // conditions().ChangeHealth, то есть с ПРИБАВКОЙ. «Задать 0.7» прибавляло
    // 0.7 к текущему, «задать 0» не делало ничего вовсе - отсюда и здоровье,
    // которое «стоит на нуле и не ставится».
    CEntity* entity = smart_cast<CEntity*>(SdkGameObject(id));
    if (!entity)
        return false;

    clamp(health, 0.f, 1.f);

    // Мёртвому здоровье не возвращаем. Смерть в X-Ray - не значение поля, а
    // состояние: труп уже потерял скриптовую логику, его физическая оболочка
    // переведена в рэгдолл, а анимационный менеджер снят. Одно только
    // SetfHealth оставляет объект в этой раскладке, но с g_Alive() == true, и
    // ближайший же апдейт ИИ идёт по указателям, которых больше нет.
    //
    // Отказ здесь честнее падения: воскрешение - это отдельная процедура, а не
    // побочный эффект правки числа.
    if (!entity->g_Alive() && health > 0.f)
    {
        Msg("! sdk: object [%d] is dead, health cannot be restored this way", id);
        return false;
    }

    entity->SetfHealth(health);
    return true;
}

bool __cdecl xrGameNpcGetHealth(u32 id, float* out)
{
    CEntity* entity = smart_cast<CEntity*>(SdkGameObject(id));
    if (!entity || !out)
        return false;
    *out = entity->GetfHealth();
    return true;
}


// Пересборка всего, что привязано к скелету, после подмены визуала.
// Объявление и объяснение - в visual_rebind.h.
void rebind_after_visual_change_domain(CGameObject* object) // net1246 (G1b.12): механизм зовёт rebind_after_visual_change
{
    if (!object || !object->Visual())
        return;

    // Менеджер анимаций: reload() перечитывает привязку к скелету (m_visual,
    // m_skeleton_animated, таблицу анимаций), reinit() сбрасывает состояние
    // поверх неё. Именно reload() игра зовёт при спавне сталкера -
    // ai_stalker.cpp, сразу после net_Spawn. Одного reinit() мало: он к скелету
    // не притрагивается вовсе.
    if (CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(object))
    {
        if (smart_cast<IKinematicsAnimated*>(object->Visual()))
        {
            stalker->animation().reload();
            stalker->animation().reinit();
        }
    }
    else if (CCustomMonster* monster = smart_cast<CCustomMonster*>(object))
    {
        monster->reload(monster->cNameSect().c_str());
        monster->reinit();
    }

    // Физподдержка строится ПО ВИЗУАЛУ и смену его не переживает.
    //
    // Главное здесь - контроллер IK. CIKLimbsController::Create разбирает
    // скелет один раз: берёт из user data визуала число конечностей и
    // запоминает цепочки костей. После подмены модели цепочки продолжают
    // указывать на кости ПРЕЖНЕГО скелета, и доводка ступней к земле считается
    // по чужим костям - персонаж уезжает вверх. Заодно пересобираются анимации
    // смерти и попаданий, тоже снятые со старого скелета.
    if (CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object))
    {
        if (CCharacterPhysicsSupport* support = holder->character_physics_support())
            support->in_ChangeVisual();
    }

    // И пересчёт костей, как это делает CActor::ChangeVisual: без него первый
    // кадр после смены рисуется по старым матрицам.
    if (IKinematics* kinematics = smart_cast<IKinematics*>(object->Visual()))
    {
        kinematics->CalculateBones_Invalidate();
        kinematics->CalculateBones(TRUE);
    }
}

bool __cdecl xrGameNpcSetVisual(u32 id, pcstr visual)
{
    CGameObject* object = SdkGameObject(id);
    if (!object || !visual || !*visual || !SdkVisualExists(visual))
        return false;

    // ChangeVisual есть только у актёра - он там переопределён ради своих
    // закешированных костей и физической оболочки.
    if (CActor* actor = smart_cast<CActor*>(object))
    {
        actor->ChangeVisual(visual);
        SdkNetVisualChanged(object, visual); // net87
        return true;
    }

    // Запоминаем прежний визуал: если новый не подойдёт, надо вернуть как было,
    // а не оставить персонажа с моделью, которую он не умеет анимировать.
    const shared_str previous = object->cNameVisual();
    object->cNameVisual_set(visual);

    // Одного cNameVisual_set мало, и reinit() тут не тот вызов - это была моя
    // ошибка, из-за которой персонаж и оставался «костюмом».
    //
    // CStalkerAnimationManager::reinit() сбрасывает СОСТОЯНИЕ: направление,
    // таймеры, очередь скриптовых анимаций. К скелету он не притрагивается. А
    // привязка к скелету живёт в reload(): там заново берутся m_visual,
    // m_skeleton_animated, таблица анимаций этого скелета (m_data_storage) и
    // раздаются костные обработчики. Именно её игра и зовёт при спавне
    // сталкера - ai_stalker.cpp:536, сразу после net_Spawn.
    //
    // Без reload() менеджер продолжал показывать на СТАРЫЙ скелет: новая модель
    // оставалась в позе привязки, то есть висела в воздухе пустой оболочкой.
    if (smart_cast<CAI_Stalker*>(object) && !smart_cast<IKinematicsAnimated*>(object->Visual()))
    {
        // reload() берёт IKinematicsAnimated нового визуала и лезет в таблицу
        // анимаций этого скелета. Если визуал не анимированный - выбрали модель
        // предмета, декорации, чего угодно из meshes, - smart_cast вернёт
        // nullptr, VERIFY в Release промолчит, и следующая строка обратится по
        // нулевому адресу. Это и был access violation при чтении 0xC8.
        SdkTrace("~ sdk visual: [%s] is not an animated model, refusing", visual);
        object->cNameVisual_set(previous);
        return false;
    }

    rebind_after_visual_change(object);
    SdkNetVisualChanged(object, visual); // net87
    return true;
}

bool __cdecl xrGameNpcGiveItem(u32 id, pcstr section)
{
    if (!section || !*section || !ai().get_alife())
        return false;

    CGameObject* object = SdkGameObject(id);
    if (!object || !smart_cast<CInventoryOwner*>(object))
        return false;

    // Именно spawn_item2, а не spawn_item: у онлайнового родителя предмет надо
    // не просто создать на сервере, а провести через M_SPAWN, иначе клиент о
    // нём не узнает и в руках он не окажется. Это ровно то, что стоит за
    // alife():create в скриптах, только без сборки Lua-строки на каждый вызов.
    auto& alife = *const_cast<CALifeSimulator*>(ai().get_alife());
    return CALifeSimulator__spawn_item2(&alife, section, object->Position(),
        object->ai_location().level_vertex_id(), object->ai_location().game_vertex_id(),
        object->ID()) != nullptr;
}

bool __cdecl xrGameNpcDropItem(u32 itemId)
{
    CScriptGameObject* item = SdkFindObject(itemId);
    if (!item)
        return false;

    // Уничтожение, а не выбрасывание: постановке нужно убрать лишнее из кадра,
    // а выброшенный предмет остаётся лежать под ногами и попадает в кадр.
    //
    // Но НЕ через Kill: тот работает с CEntity - живыми существами, - а предмет
    // инвентаря им не является. Внутри Kill стояло разыменование до проверки на
    // null, и вызов на предмете просто ронял игру; проверку я поправил, но и
    // после неё Kill на предмете лишь напишет в лог и ничего не сделает.
    //
    // DestroyObject - это то, чем движок убирает предметы у себя: так уходит
    // отстрелянная гильза (Actor_Weapon.cpp), выпитая бутылка (BottleItem.cpp),
    // сработавший артефакт. Объект помечается на удаление и снимается уровнем
    // следующим кадром, владелец узнаёт об этом через net_Destroy.
    item->object().DestroyObject();
    return true;
}

bool __cdecl xrGameNpcActiveItem(u32 id, u32 itemId)
{
    CScriptGameObject* owner = SdkFindObject(id);
    CScriptGameObject* item = SdkFindObject(itemId);
    if (!owner || !item)
    {
        SdkTrace("~ sdk to hands: object %u or item %u not found", id, itemId);
        return false;
    }

    SdkTrace("~ sdk to hands: [%s] -> [%s]",
        item->object().cName().c_str(), owner->object().cName().c_str());

    // У сталкера оружие в руках выбирает его планировщик - CObjectHandler, - и
    // спорить с ним сетевыми событиями бесполезно: лог показал, что
    // MakeItemActive доходит, слот принимается, отказа нет - и ничего не
    // меняется, потому что планировщик переигрывает тем же кадром.
    //
    // Родной путь - сказать планировщику, что его цель теперь этот предмет.
    // Ровно так делает set_item из скриптов (script_game_object2.cpp:105), и
    // так же SDK уже держит сталкера в покое при одалживании
    // (set_goal(eObjectActionIdle)). Цель у планировщика одна, поэтому она и
    // держится, пока её не сменят.
    if (CAI_Stalker* stalker = SdkAsStalker(owner))
    {
        // Очередь - пустой, иначе цель не доживёт до следующего тика.
        // bfAssignMovement каждый тик зовёт set_goal(type) без предмета, то
        // есть set_goal(type, nullptr), и обнуляет наш выбор, пока в очереди
        // висит хоть одно движение. При пустой очереди ProcessScripts выходит
        // сразу, и цель стоит.
        owner->ResetActionQueue();
        stalker->set_goal(MonsterSpace::eObjectActionIdle,
                          smart_cast<CGameObject*>(&item->object()));
        {
            const auto& conditions = stalker->CObjectHandler::planner().target_state().conditions();
            const u32 goal = conditions.empty() ? u32(-1) : u32(conditions.back().condition());
            SdkTrace("~ sdk to hands: goal set -> %u (item %u, state %u), plan=%u",
                goal, goal >> 16, goal & 0xffff,
                u32(stalker->CObjectHandler::planner().solution().size()));
        }
        return true;
    }

    // Актёру и всем остальным - как раньше: через слоты.
    owner->MakeItemActive(item);
    return true;
}

// Звук держим сами. ref_sound - объект с временем жизни: отпустишь его сразу
// после play_at_pos, и звук оборвётся, не начавшись. По одному на объект:
// вторая реплика поверх первой - не хор, а ошибка постановки.
//
// Позицию приходится обновлять каждый кадр самим. play_at_pos ставит её
// однократно, а g_object эмиттеру нужен только чтобы разослать событие ИИ -
// на положение источника он не влияет. Без этого реплика оставалась там, где
// персонаж стоял в момент начала, и уходила от него по мере движения.
namespace
{
xr_map<u16, ref_sound> s_voices;

// --- рот ------------------------------------------------------------------
//
// Липсинка в стоковом X-Ray нет вовсе: лица у персонажей неподвижны, и ни одной
// кости рта в игровом коде не используется. Но в скелете она есть - сразу за
// bip01_head идёт jaw_1. Этого хватает, чтобы челюсть шевелилась, пока звучит
// реплика.
//
// Именно «пока звучит», а не «по громкости»: огибающую движок наружу не отдаёт,
// у ref_sound есть позиция и громкость, но не форма волны. Поэтому две синусоиды
// разной частоты, сложенные и подрезанные снизу. Одна давала бы метроном; две
// дают неровность, которая на разговорной дистанции читается как речь, а подрез
// - сомкнутые губы между слогами.
constexpr pcstr SDK_JAW_BONE = "jaw_1";
constexpr float SDK_JAW_ANGLE = 0.16f;   // ~9 градусов в самом открытом

void SdkMouthCallback(CBoneInstance* B)
{
    // Фаза от id: иначе группа говорящих открывает рты в такт, и это заметно
    // сильнее, чем сама неточность движения.
    const float phase = float(reinterpret_cast<uintptr_t>(B->callback_param()) % 32u) * 0.37f;
    const float t = Device.fTimeGlobal * 11.f + phase;
    float open = 0.6f * std::sin(t) + 0.4f * std::sin(t * 2.7f);
    open = (open + 1.f) * 0.5f;          // из [-1,1] в [0,1]
    if (open < 0.05f)
        open = 0.f;

    // Поворот вокруг X - как открывается челюсть у bip01-скелета. Если на
    // модели рот поедет вбок, менять надо здесь: setXYZ(x, y, z).
    //
    // Смещение сохраняем и возвращаем, как это делает CActor::HeadCallback:
    // mulA_43 иначе уводит кость с её места, а нам нужен только поворот.
    const Fvector c = B->mTransform.c;
    Fmatrix spin;
    spin.setXYZ(SDK_JAW_ANGLE * open, 0.f, 0.f);
    B->mTransform.mulA_43(spin);
    B->mTransform.c = c;
}

// Параметром отдаём id ЗНАЧЕНИЕМ, а не указателем на запись в s_voices: запись
// удаляется, когда реплика доиграла, и указатель на неё пережил бы обработчик.
void SdkMouthSet(CGameObject* object, bool on)
{
    IKinematics* K = object ? smart_cast<IKinematics*>(object->Visual()) : nullptr;
    if (!K)
        return;
    const u16 bone = K->LL_BoneID(SDK_JAW_BONE);
    if (bone == BI_NONE)
        return;   // у собаки, у ящика челюсти нет - это не ошибка, просто молчат
    if (on)
        K->LL_GetBoneInstance(bone).set_callback(bctCustom, SdkMouthCallback,
            reinterpret_cast<void*>(uintptr_t(object->ID())));
    else
        K->LL_GetBoneInstance(bone).set_callback(bctCustom, nullptr, nullptr);
}

void SdkVoicesFollow()
{
    for (auto it = s_voices.begin(); it != s_voices.end();)
    {
        CGameObject* object = SdkGameObject(it->first);
        if (!object || !it->second._feedback())
        {
            // Рот закрываем ДО того, как забудем про реплику: иначе челюсть
            // останется приоткрытой до следующей смены визуала.
            SdkMouthSet(object, false);
            it = s_voices.erase(it); // объект ушёл или звук доиграл
            continue;
        }
        it->second.set_position(object->Position());
        ++it;
    }
}
}

bool __cdecl xrGameNpcSay(u32 id, pcstr sound)
{
    CGameObject* object = SdkGameObject(id);
    if (!object || !sound || !*sound)
        return false;

    // Не через external_sound_start: тот работает только для CAI_Trader -
    // стационарных торговцев, - а на обычном сталкере молча пишет в лог
    // "Cannot cast sctipt game object to trader" и не делает ничего. Отсюда и
    // «проигрывание звука не работает».
    ref_sound& voice = s_voices[object->ID()];
    voice.stop();
    if (!voice.create(sound, st_Effect, sg_SourceType))
    {
        s_voices.erase(object->ID());
        SdkMouthSet(object, false);   // прежняя реплика могла оставить рот открытым
        Msg("! sdk: sound [%s] not found", sound);
        return false;
    }

    voice.play_at_pos(object, object->Position());
    SdkMouthSet(object, true);
    return true;
}

// --- замирание ------------------------------------------------------------
//
// «Доиграть и застыть» - не свойство анимации, а отсутствие следующей. Когда
// очередь пустеет, ИИ возвращает объекту свою логику, та ставит idle, и поза
// уезжает. Поэтому замирание делается из двух частей: у объекта отбирается
// логика (скриптовое управление), а скорость всех активных блендов каждый кадр
// зануляется - тогда скелет остаётся ровно в том кадре, до которого доиграл.
//
// Скорость правится каждый кадр, а не один раз: анимационный менеджер сталкера
// пересобирает бленды по своему усмотрению, и разовая правка живёт до
// ближайшего пересчёта.

namespace
{
struct SdkBlendSpeed final : public IterateBlendsCallback
{
    float speed;
    explicit SdkBlendSpeed(float value) : speed(value) {}
    void operator()(CBlend& blend) override { blend.speed = speed; }
};

xr_map<u16, bool> s_frozen;

void SdkApplyFreeze(CGameObject* object, float speed)
{
    auto* animated = smart_cast<IKinematicsAnimated*>(object->Visual());
    if (!animated)
        return;
    SdkBlendSpeed apply(speed);
    animated->LL_IterateBlends(apply);
}
} // namespace

bool __cdecl xrGameNpcRemove(u32 id)
{
    CGameObject* object = SdkGameObject(id);
    if (!object || smart_cast<CActor*>(object))
        return false;
    object->DestroyObject(); // как xrGameNpcDropItem: объект уходит следующим кадром, владелец узнаёт через net_Destroy
    return true;
}

bool __cdecl xrGameNpcFreeze(u32 id, bool on)
{
    CGameObject* object = SdkGameObject(id);
    if (!object)
        return false;

    if (on)
    {
        // Сначала отобрать логику, потом остановить бленды: в обратном порядке
        // ИИ успевает поставить свою анимацию между двумя вызовами.
        xrGameNpcScriptControl(id, true);
        xrGameNpcClearActions(id);
        s_frozen[object->ID()] = true;
        SdkApplyFreeze(object, 0.f);
    }
    else
    {
        s_frozen.erase(object->ID());
        SdkApplyFreeze(object, 1.f);
        xrGameNpcScriptControl(id, false);
    }
    return true;
}

bool __cdecl xrGameNpcFrozen(u32 id)
{
    return s_frozen.find(static_cast<u16>(id)) != s_frozen.end();
}

void __cdecl xrGameSdkShutdown()
{
    // Реплики держим мы сами - по одному ref_sound на объект, - и до сих пор их
    // никто не отпускал: карта статическая и переживала выключение движка.
    //
    // Это и роняло выход из программы. ~TaskManager (TaskManager.cpp:181) прямо
    // сказано «Finish all pending tasks», и он доигрывает очередь - а к этому
    // моменту ~CApplication уже разобрал звук. Очередной префилл эмиттера уходил
    // в разрушенный рендер, отсюда стек, начинавшийся с
    // CSoundRender_Emitter::fill_block.
    //
    // Зовётся из xrsdk_stop ДО s_app->End(): пока звук жив, эмиттеры есть чем
    // остановить.
    for (auto& entry : s_voices)
    {
        SdkMouthSet(SdkGameObject(entry.first), false);
        entry.second.stop();
    }
    s_voices.clear();
}

bool __cdecl xrGameNpcSayStop(u32 id)
{
    const auto it = s_voices.find(static_cast<u16>(id));
    if (it == s_voices.end())
        return false;
    it->second.stop();
    s_voices.erase(it);
    SdkMouthSet(SdkGameObject(id), false);
    return true;
}

// --- редактор трансформа --------------------------------------------------
//
// Гизмо с осевыми ручками требует ImGuizmo и режима full, где ImGui забирает
// мышь себе. Здесь мышью владеет Qt, и координаты он даёт точные, поэтому
// жест один и тот же для всех трёх операций: нажал на объекте, потянул,
// отпустил, а что именно меняется - решают режим и ось.
//
// Перемещение считается пересечением луча с плоскостью: точка захвата
// запоминается при нажатии, поэтому объект не прыгает центром под курсор.
// Поворот и масштаб от плоскости не зависят и берут смещение курсора по
// экрану - так их и делают везде, и так они предсказуемы при любом ракурсе.
//
// Углы и масштаб движок сам по объекту не хранит: угол есть только у серверной
// копии, а масштаба нет нигде - в X-Ray его просто не предусмотрено. Поэтому
// то и другое живёт в таблице здесь и раскладывается обратно в XFORM каждый
// кадр: UpdateCL и физика перезаписывают XFORM по своему усмотрению и без
// повторного наложения масштаб слетал бы через кадр.
//
// Про масштаб важно знать честно: он визуальный. В level.spawn его записать
// некуда, и ИИ с навигацией видят объект прежнего размера.

namespace
{
struct SdkEdit
{
    Fvector position{};
    Fvector angles{}; // x - тангаж, y - рыскание, z - крен; как o_Angle на сервере
    Fvector scale{ 1.f, 1.f, 1.f };
    bool rotated = false; // угол задан руками, а не подсмотрен у объекта
    bool pinned = false;  // держим силой каждый кадр
};

xr_map<u16, SdkEdit> s_edits;

bool s_dragging = false;
int s_drag_mode = 0; // 0 перемещение, 1 поворот, 2 масштаб
int s_drag_axis = 0;
float s_drag_nx = 0.f;
float s_drag_ny = 0.f;
Fvector s_drag_start{};  // где объект стоял в момент нажатия
Fvector s_drag_grab{};   // где луч пересёк плоскость в момент нажатия
Fvector s_drag_normal{}; // нормаль плоскости перетаскивания
SdkEdit s_drag_edit{};   // углы и масштаб на момент нажатия

// Плоскость через точку `at` с нормалью `normal`; возвращает точку пересечения.
bool SdkRayPlane(const Fvector& origin, const Fvector& direction, const Fvector& at,
    const Fvector& normal, Fvector& result)
{
    const float denominator = direction.dotproduct(normal);
    if (_abs(denominator) < EPS_S)
        return false; // луч скользит вдоль плоскости

    Fvector to_plane;
    to_plane.sub(at, origin);
    const float distance = to_plane.dotproduct(normal) / denominator;
    if (distance <= 0.f)
        return false; // плоскость за спиной

    result.mad(origin, direction, distance);
    return true;
}

Fvector SdkDragNormal(int axis)
{
    if (axis == 0)
        return Fvector().set(0.f, 1.f, 0.f);

    // Для перетаскивания по высоте - плоскость лицом к камере, но строго
    // отвесная: иначе взгляд сверху вниз превращает движение мыши по вертикали
    // в непредсказуемый рывок вдаль.
    Fvector normal = Device.vCameraDirection;
    normal.y = 0.f;
    if (normal.magnitude() < EPS_S)
        return Fvector().set(0.f, 0.f, 1.f);
    normal.normalize();
    normal.invert();
    return normal;
}

// Запись правки. Заводится из текущего XFORM, чтобы первый же поворот не
// сбросил тот угол, с которым объект заспавнился.
// net87: правки SDK - хосту в руки, клиентам по сети.
//
// Всё, что делает SDK, он делает прямо в своём процессе: пишет XFORM, двигает
// физическую оболочку, меняет визуал. Сеть об этом не знает. Позиции НПС до
// клиента доезжают попутно - их и так экспортирует сервер каждым апдейтом, - а
// ящики, масштаб и смена модели не уходят никуда: масштаба в сетевом протоколе
// нет вовсе, а спящую физическую оболочку сервер не экспортирует.
//
// Поэтому у правок свой канал: M_SDK_EDIT с идентификатором объекта, матрицей
// (позиция, углы, масштаб), признаком закрепления и - когда менялся - именем
// визуала. Клиент применяет его тем же SdkApplyTransform, что и хост.
//
// Шлём не каждый кадр: во время перетаскивания правка меняется непрерывно, а
// закреплённые объекты SdkApplyTransform трогает КАЖДЫЙ кадр, чтобы удержать
// их на месте. Поэтому объект помечается «изменился» только при реальном
// отличии от последнего отправленного состояния, а отправка идёт пачкой из
// кадрового хука, не чаще 10 раз в секунду; конец перетаскивания шлёт сразу.
namespace
{
struct SdkNetSent
{
    Fvector position{};
    Fvector angles{};
    Fvector scale{ 1.f, 1.f, 1.f };
    bool pinned = false;
    bool valid = false;
};

xr_map<u16, SdkNetSent> s_net_sent;
xr_vector<u16> s_net_dirty;
u32 s_net_last_flush = 0;

bool SdkNetActive()
{
    // Правки уходят только с хоста и только когда есть кому их слушать.
    return g_pGameLevel && Level().Server && Level().IsServer();
}

void SdkNetMarkDirty(u16 id)
{
    if (!SdkNetActive())
        return;
    if (std::find(s_net_dirty.begin(), s_net_dirty.end(), id) == s_net_dirty.end())
        s_net_dirty.push_back(id);
}

enum SdkNetFlags : u8
{
    sdk_net_pinned = 1 << 0,
    sdk_net_transform = 1 << 1,
    sdk_net_visual = 1 << 2,
};

void SdkNetSend(CGameObject* object, const SdkEdit& edit, const Fvector& position, pcstr visual, bool with_transform)
{
    if (!SdkNetActive() || !object)
        return;

    u8 flags = 0;
    if (edit.pinned)
        flags |= sdk_net_pinned;
    if (with_transform)
        flags |= sdk_net_transform;
    if (visual && *visual)
        flags |= sdk_net_visual;
    if (!(flags & (sdk_net_transform | sdk_net_visual)))
        return;

    NET_Packet P;
    P.w_begin(M_SDK_EDIT);
    P.w_u16(object->ID());
    P.w_u8(flags);
    P.w_vec3(position);
    P.w_vec3(edit.angles);
    P.w_vec3(edit.scale);
    P.w_stringZ(visual ? visual : "");

    // Своему же клиенту не шлём: правку он уже применил напрямую.
    ClientID exclude = BroadcastCID;
    if (IClient* host = Level().Server->GetServerClient())
        exclude = host->ID;
    Level().Server->SendBroadcast(exclude, P, net_flags(TRUE, TRUE));

    // Серверная сущность - чтобы тот, кто подключится позже, получил объект уже
    // на новом месте и в новой модели.
    if (CSE_Abstract* entity = Level().Server->ID_to_entity(object->ID()))
    {
        if (with_transform)
        {
            entity->o_Position.set(position);
            entity->o_Angle.set(edit.angles);
        }
        if (visual && *visual)
            if (CSE_Visual* visual_entity = smart_cast<CSE_Visual*>(entity))
                visual_entity->set_visual(visual);
    }

    SdkNetSent& sent = s_net_sent[object->ID()];
    sent.position = position;
    sent.angles = edit.angles;
    sent.scale = edit.scale;
    sent.pinned = edit.pinned;
    sent.valid = true;
}

void SdkNetRemember(u16 id, const Fvector& position, const Fvector& angles, const Fvector& scale, bool pinned)
{
    SdkNetSent& sent = s_net_sent[id];
    sent.position = position;
    sent.angles = angles;
    sent.scale = scale;
    sent.pinned = pinned;
    sent.valid = true;
}

void SdkNetFlush(bool force)
{
    if (!SdkNetActive() || s_net_dirty.empty())
        return;
    if (!force && Device.dwTimeGlobal - s_net_last_flush < 100)
        return;
    s_net_last_flush = Device.dwTimeGlobal;

    for (const u16 id : s_net_dirty)
    {
        CGameObject* object = SdkGameObject(id);
        if (!object)
            continue;
        const auto it = s_edits.find(id);
        if (it == s_edits.end())
            continue;
        SdkNetSend(object, it->second, object->Position(), nullptr, true);
    }
    s_net_dirty.clear();
}

// net91: лампы SDK - клиентам.
//
// Лампа, поставленная в SDK, это не сущность мира, а ref_light в процессе
// хоста: ни спавна, ни апдейта объектов у неё нет, поэтому у клиента её и не
// было. Заводить ради неё серверную сущность не нужно - те же функции
// SdkLight* лежат в движке (ENGINE_API) и у клиента работают ровно так же.
// Поэтому канал простой: хост опрашивает свои лампы, а изменившиеся шлёт
// сообщением M_SDK_LIGHT, клиент заводит у себя лампу под тем же номером.
//
// Опрос, а не уведомление из движка: лампу двигает кто угодно - обёртка SDK,
// скрипт, будущий редактор, - и ловить каждую точку вызова означало бы тянуть
// сеть в xrEngine, чего слой не разрешает. Сравнение с последним отправленным
// состоянием делает опрос дешёвым: пока рига не трогают, по сети не идёт ничего.
struct SdkLightNetState
{
    int type{};
    float r{}, g{}, b{}, brightness{}, range{}, cone{};
    bool shadow{};
    bool active{};
    Fvector position{};
    Fvector direction{};
    bool present{};
};

xr_map<u16, SdkLightNetState> s_light_sent;
u32 s_light_last_flush = 0;
u32 s_light_last_resend = 0;

enum SdkLightNetFlags : u8
{
    sdk_light_present = 1 << 0,
    sdk_light_active = 1 << 1,
    sdk_light_shadow = 1 << 2,
};

bool SdkLightNetSame(const SdkLightNetState& a, const SdkLightNetState& b)
{
    // Позицию сравниваем с допуском: лампа на камере дрожит на доли миллиметра
    // каждый кадр, и точное сравнение гнало бы пакет десять раз в секунду.
    return a.present == b.present && a.active == b.active && a.shadow == b.shadow && a.type == b.type &&
        fsimilar(a.r, b.r) && fsimilar(a.g, b.g) && fsimilar(a.b, b.b) && fsimilar(a.brightness, b.brightness) &&
        fsimilar(a.range, b.range) && fsimilar(a.cone, b.cone) &&
        a.position.similar(b.position, 0.01f) && a.direction.similar(b.direction, 0.01f);
}

void SdkLightNetSend(u16 id, const SdkLightNetState& state)
{
    if (!SdkNetActive())
        return;

    u8 flags = 0;
    if (state.present)
        flags |= sdk_light_present;
    if (state.active)
        flags |= sdk_light_active;
    if (state.shadow)
        flags |= sdk_light_shadow;

    NET_Packet P;
    P.w_begin(M_SDK_LIGHT);
    P.w_u16(id);
    P.w_u8(flags);
    if (state.present)
    {
        P.w_u8(u8(state.type));
        P.w_float(state.r);
        P.w_float(state.g);
        P.w_float(state.b);
        P.w_float(state.brightness);
        P.w_float(state.range);
        P.w_float(state.cone);
        P.w_vec3(state.position);
        P.w_vec3(state.direction);
    }

    // Своему клиенту не шлём: у хоста лампа уже стоит.
    ClientID exclude = BroadcastCID;
    if (IClient* host = Level().Server->GetServerClient())
        exclude = host->ID;
    Level().Server->SendBroadcast(exclude, P, net_flags(TRUE, TRUE));
}

void SdkLightNetFlush(bool force)
{
    if (!SdkNetActive())
        return;
    if (!force && Device.dwTimeGlobal - s_light_last_flush < 100)
        return;
    s_light_last_flush = Device.dwTimeGlobal;

    // Раз в пять секунд забываем отправленное и шлём риг целиком. Так лампы
    // получает и тот, кто подключился уже после того, как их поставили, - без
    // отдельного хука на подключение, которого у канала правок тоже нет.
    if (Device.dwTimeGlobal - s_light_last_resend > 5000)
    {
        s_light_last_resend = Device.dwTimeGlobal;
        s_light_sent.clear();
    }

    const int count = SdkLightCount();
    for (int id = 0; id < count; ++id)
    {
        SdkLightNetState now;
        now.present = SdkLightGetState(id, now.type, now.r, now.g, now.b, now.brightness, now.range, now.cone,
            now.shadow, now.active, now.position, now.direction);

        const auto it = s_light_sent.find(u16(id));
        if (it != s_light_sent.end() && SdkLightNetSame(it->second, now))
            continue;
        if (it == s_light_sent.end() && !now.present)
            continue; // слот пуст и всегда был пуст - рассказывать нечего

        if (it == s_light_sent.end() || it->second.present != now.present)
            DiagMsg("~ sdk light: id=%d %s (type=%d range=%.1f cone=%.0f shadow=%d active=%d)", id,
                now.present ? "broadcast" : "removed", now.type, now.range, now.cone, int(now.shadow),
                int(now.active));

        SdkLightNetSend(u16(id), now);
        s_light_sent[u16(id)] = now;
    }

    // Слоты, которые хост успел отдать совсем: список ламп мог укоротиться.
    for (auto& sent : s_light_sent)
    {
        if (!sent.second.present || int(sent.first) < count)
            continue;
        sent.second.present = false;
        sent.second.active = false;
        SdkLightNetSend(sent.first, sent.second);
    }
}

// Клиент: список того, что мы завели по сети, - чтобы на выходе с уровня
// погасить именно их. Держать ref_light дольше рендера нельзя.
xr_vector<u16> s_light_remote;
} // namespace

SdkEdit& SdkEditOf(CGameObject* object)
{
    const auto it = s_edits.find(object->ID());
    if (it != s_edits.end())
        return it->second;

    SdkEdit fresh;
    object->XFORM().getXYZ(fresh.angles);
    return s_edits.emplace(object->ID(), fresh).first->second;
}

void SdkNetVisualChanged(CGameObject* object, pcstr visual)
{
    if (!object || !visual || !*visual)
        return;
    SdkNetSend(object, SdkEditOf(object), object->Position(), visual, false);
}

// Пока объект не поворачивали руками, его угол берётся из живого XFORM. Иначе
// сдвинутый сталкер разворачивался бы обратно в ту сторону, куда смотрел в
// момент первой правки: он поворачивается сам, а таблица об этом не знает.
void SdkRefreshAngles(CGameObject* object, SdkEdit& edit)
{
    if (!edit.rotated)
        object->XFORM().getXYZ(edit.angles);
}

// То же, но с готовой матрицей поворота - для живых, у которых поворот идёт
// через менеджер движения и матрица должна совпадать с ним, а не с edit.angles.
Fmatrix SdkComposeWithRotation(const SdkEdit& edit, const Fmatrix& rotation, const Fvector& position)
{
    Fmatrix result;
    if (edit.scale.similar(Fvector().set(1.f, 1.f, 1.f), EPS_L))
    {
        result.set(rotation);
    }
    else
    {
        Fmatrix scaling;
        scaling.scale(edit.scale);
        result.mul_43(scaling, rotation);
    }
    result.c.set(position);
    return result;
}

// Собрать XFORM: сначала масштаб, потом поворот, в конце перенос.
Fmatrix SdkComposeTransform(const SdkEdit& edit, const Fvector& position)
{
    Fmatrix rotation;
    rotation.setXYZ(edit.angles);

    Fmatrix result;
    if (edit.scale.similar(Fvector().set(1.f, 1.f, 1.f), EPS_L))
    {
        result.set(rotation);
    }
    else
    {
        Fmatrix scaling;
        scaling.scale(edit.scale);
        result.mul_43(scaling, rotation);
    }
    result.c.set(position);
    return result;
}

// Переставить объект. Единого способа нет: у монстров своя процедура (иначе
// детальный путь остаётся от старого места), у актёра своя, у всего с
// физической оболочкой надо двигать и её - голая запись в XFORM оставляет
// коллизионное тело на прежнем месте.
// Всё, что персонаж держит в руках или носит на поясе, - это отдельные объекты
// со своим XFORM. Движок ставит их каждый кадр по кости владельца, а масштаб,
// который мы дописали владельцу, до них не доходит: получается великан с
// автоматом обычного размера, висящим на прежней высоте.
//
// Поэтому масштабируем их сами, и по-простому: сдвиг от центра владельца
// умножаем на масштаб, базис - тоже. Никаких умножений матриц в неизвестном
// порядке: и то и другое здесь очевидно, а проверить сложную формулу на живом
// сталкере получится только у того, кто запустит игру.
void SdkScaleAttachments(CGameObject* owner, const Fvector& scale)
{
    if (scale.similar(Fvector().set(1.f, 1.f, 1.f), EPS_L))
        return;

    // Для базиса берём среднее: неравномерный масштаб иначе перекосил бы модель
    // предмета, а он к скелету владельца отношения не имеет.
    const float basis = (scale.x + scale.y + scale.z) / 3.f;
    const Fvector centre = owner->Position();

    const auto rescale = [&](CGameObject* item)
    {
        if (!item || !item->Visual())
            return;

        Fmatrix& form = item->XFORM();
        Fvector offset;
        offset.sub(form.c, centre);
        offset.x *= scale.x;
        offset.y *= scale.y;
        offset.z *= scale.z;
        form.c.add(centre, offset);

        form.i.mul(basis);
        form.j.mul(basis);
        form.k.mul(basis);
    };

    if (CAttachmentOwner* attachments = smart_cast<CAttachmentOwner*>(owner))
    {
        for (CAttachableItem* attached : attachments->attached_objects())
            if (attached)
                rescale(smart_cast<CGameObject*>(&attached->item().object()));
    }

    if (CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(owner))
    {
        if (CInventoryItem* active = inventory_owner->inventory().ActiveItem())
            rescale(smart_cast<CGameObject*>(&active->object()));
    }
}

void SdkApplyTransform(CGameObject* object, SdkEdit& edit, const Fvector& position, bool pin = true)
{
    SdkRefreshAngles(object, edit);

    // Переставленное и повёрнутое дальше держим силой. Иначе поставленное не
    // стоит: физика тянет ящик обратно на пол, ИИ уводит сталкера по своим
    // делам, а UpdateCL переписывает XFORM каждым кадром - и правка живёт
    // ровно до следующего.
    //
    // А вот масштаб не пришпиливает. Пришпиливал - и увеличенный сталкер
    // "топтался на месте": ноги шли, анимация играла, но каждый кадр мы
    // возвращали его в ту точку, где он был в момент изменения размера.
    // Размер и место - разные вещи, и держать силой надо только второе.
    // Живых не пришпиливаем. Пришпиленному кадровый хук возвращает XFORM из
    // сохранённой точки каждым кадром - для ящика это «стоит там, где
    // поставили», а для сталкера «топчется на месте»: ноги идут, анимация
    // играет, позиция не меняется. Персонажа ставят в кадр, а не приколачивают;
    // если держать его силой всё-таки нужно, для этого есть отдельная кнопка
    // «закрепить», и она никуда не делась.
    const CEntityAlive* alive = smart_cast<const CEntityAlive*>(object);
    const bool living = alive && alive->g_Alive();
    if (pin && !living)
    {
        edit.position.set(position);
        edit.pinned = true;
    }
    else if (pin)
    {
        edit.position.set(position); // на случай, если закрепят потом
    }

    const Fmatrix transform = SdkComposeTransform(edit, position);

    // Труп - это уже не персонаж, а рэгдолл. Контроллер движения у него снят,
    // ForceTransform уходит в никуда, и тело оставалось на месте: «не реагирует
    // на перемещение». Двигать его надо через физическую оболочку, как ящик,
    // поэтому мёртвые идут по общей ветке, а не по своей.
    CCustomMonster* monster = living ? smart_cast<CCustomMonster*>(object) : nullptr;
    CActor* actor = living ? smart_cast<CActor*>(object) : nullptr;

    // Что ложится в XFORM. Ящику и трупу - transform как есть; живому при
    // заданном руками угле - матрица от угла менеджера движения, см. ниже.
    Fmatrix applied = transform;

    if (monster)
    {
        // Поворот живого - штатными средствами движка, без записи в матрицу.
        //
        // Замер (yaw want / before / after / bone) показал: запись в XFORM
        // берётся на один кадр, а в начале следующего heading возвращается к
        // исходному числу - это Exec_Look собирает корень из m_body. Значит
        // хозяин поворота живого - менеджер движения, и говорить надо с ним.
        //
        // Два адресата, и нужны оба. m_body.target - куда тело; Exec_Look
        // доводит current со скоростью персонажа, ноги отыгрывают штатный
        // разворот, ничего не прыгает. И взгляд, sight().setup - тем же
        // вызовом, которым движок применяет watch-действие
        // (ai_stalker_script_entity.cpp:105): иначе стоячий «смотри на камеру»
        // из _acknowledge каждый кадр переписывал бы target обратно, и
        // поворачивался бы только торс. torso_look=true - торс идёт за телом.
        //
        // В XFORM для живого - угол, который движок держит СЕЙЧАС: место и
        // масштаб наши, поворот его. Знак: yaw = -heading
        // (CustomMonster.cpp:1355, CustomMonster_VCPU.cpp:40); направление из
        // yaw - setHP(-yaw, 0), как movement_manager_game.cpp:172.
        if (edit.rotated)
        {
            const float yaw = -edit.angles.y;
            monster->movement().m_body.target.yaw = yaw;
            if (CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(monster))
            {
                Fvector direction;
                direction.setHP(-yaw, 0.f);
                stalker->sight().setup(SightManager::eSightTypeDirection, direction, true);
            }
        }
        {
            Fmatrix rotation;
            rotation.setHPB(-monster->movement().m_body.current.yaw,
                            -monster->movement().m_body.current.pitch, 0.f);
            applied = SdkComposeWithRotation(edit, rotation, position);
        }

        monster->movement().detail().make_inactual();
        if (monster->animation_movement_controlled())
            monster->destroy_anim_mov_ctrl();

        // Пока персонаж в руке, ForceTransform звать НЕЛЬЗЯ, и это оказалось
        // причиной мерцания, которое пережило три правки подряд.
        //
        // CCharacterPhysicsSupport::ForceTransform (CharacterPhysicsSupport.cpp:725)
        // третьей строкой делает вот это:
        //
        //     if (movement()->CharacterExist())
        //         movement()->EnableCharacter();
        //
        // То есть каждый наш вызов будил контроллер персонажа - тот самый,
        // который я усыплял в SdkHoldQuiet. Один Disable при захвате против
        // шестидесяти Enable в секунду: тело просыпалось, расталкивалось с
        // игроком на сумму радиусов капсул и падало, мы возвращали его назад,
        // и так кадр через кадр. Ровно та же ошибка, что была с shell->Enable()
        // у предметов, - там я её нашёл, а живую ветку не проверил.
        //
        // Поэтому у держимого пишем XFORM напрямую, а капсулу переставляем
        // SetPosition - он кладёт тело куда сказано и не будит его.
        CCharacterPhysicsSupport* physics = monster->character_physics_support();
        CPHMovementControl* movement = physics ? physics->movement() : nullptr;

        if (xrGameSdkHeld(monster->ID()) && movement && movement->CharacterExist())
        {
            monster->XFORM().set(applied);
            movement->SetPosition(applied.c);
            movement->SetVelocity(0.f, 0.f, 0.f);
            movement->DisableCharacter();
        }
        else
        {
            monster->ForceTransform(applied);
        }

        // Пространственная запись - отдельно от XFORM. По ней рендер решает,
        // попал ли объект в кадр; без обновления персонаж пропадает при
        // повороте камеры, потому что числится в секторе, где его уже нет.
        monster->spatial_move();
    }
    else if (actor)
    {
        actor->ForceTransform(transform);
        actor->spatial_move();
    }
    else
    {
        CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object);
        CPhysicsShell* shell = holder ? holder->PPhysicsShell() : nullptr;
        object->XFORM().set(transform);
        if (shell && shell->isActive())
        {
            // Физике отдаём поворот и место БЕЗ масштаба: оболочка ортонормальна
            // по построению, переносить им масштаб нечем - ниже он дописывается
            // в XFORM отдельно, и так было задумано с самого начала.
            Fmatrix rigid;
            rigid.setXYZ(edit.angles);
            rigid.c.set(position);

            // Рэгдолл - это много тел, и SetTransform переносит их все разом.
            // Enable нужен, чтобы спящее тело не вернулось туда, где заснуло...
            // но только когда предмет НЕ в руке. В руке было ровно наоборот:
            // SdkHoldQuiet усыплял оболочку, а этот Enable будил её тем же
            // кадром, физика тут же переписывала XFORM - и масштаб пропадал,
            // становясь видимым только после броска. Один Enable против одного
            // Disable, шестьдесят раз в секунду.
            if (!s_grab_hold)
                shell->Enable();

            // Рэгдолл - это много тел, и SetTransform ставит КАЖДОЕ в одну и ту
            // же матрицу: конечности сходятся в точку, и труп на экране
            // схлопывается до свёртка размером с рюкзак. Ровно это и
            // происходило при попытке поднять неживого.
            //
            // Несколько тел надо двигать относительно. Свой расчёт разницы не
            // пишем: у оболочки для этого есть SetGlTransformDynamic - он берёт
            // её текущее положение, считает разницу и раздаёт её всем телам
            // через TransformPosition (PHShell.cpp:494). Ящику с одним телом
            // разницы нет, ему оставляем прежний путь.
            //
            // net99-101 мерили этот вызов зондом и сняли с него подозрение:
            // раздаваемая разница ортонормальна (det=0.9904), масштаб единичный,
            // габарит облака тел до и после одинаков (1.38 -> 1.38). Скукоживание
            // трупа приходило не отсюда, и переписывать этот путь не нужно.
            // Перетаскивание рагдолла с тех пор идёт физганом (net102) и сюда
            // вообще не заходит; жёсткий путь остаётся для всего остального.
            if (shell->get_ElementsNumber() > 1)
                shell->SetGlTransformDynamic(rigid);
            else
                shell->SetTransform(rigid, mh_unspecified);
        }
        object->spatial_move();

    }

    // net87: правку надо унести клиентам, но только если она действительно
    // изменилась: закреплённые объекты проходят здесь каждым кадром, и без этой
    // проверки канал был бы забит повторами одного и того же.
    {
        const auto sent = s_net_sent.find(object->ID());
        const bool changed = sent == s_net_sent.end() || !sent->second.valid ||
            !sent->second.position.similar(position, EPS_L) || !sent->second.angles.similar(edit.angles, EPS_L) ||
            !sent->second.scale.similar(edit.scale, EPS_L) || sent->second.pinned != edit.pinned;
        if (changed)
            SdkNetMarkDirty(object->ID());
    }

    // Масштаб физика и ForceTransform не переносят - оболочка ортонормальна по
    // построению. Дописываем его в XFORM после них, иначе видимый размер
    // возвращался бы к исходному тем же кадром.
    if (!edit.scale.similar(Fvector().set(1.f, 1.f, 1.f), EPS_L))
    {
        object->XFORM().set(applied);
        SdkScaleAttachments(object, edit.scale);
    }

    // Серверная копия. Без неё alife при следующем обновлении вернёт объект на
    // старое место, а в level.spawn уедет то, чего мы не двигали. Масштаба у
    // неё нет - записать его туда нечем.
    if (ai().get_alife())
    {
        if (CSE_Abstract* server_object = ai().alife().objects().object(object->ID(), true))
        {
            server_object->position().set(position);
            server_object->angle().set(edit.angles);
        }
    }
}
} // namespace

// Зовётся из CLevel::OnFrame после обновления объектов: там XFORM уже переписан
// физикой и анимацией, и наложить масштаб можно только после.
namespace
{
// Осмотр оружия по клавише. Клавиатуру читает движок: SDL подменяет оконную
// процедуру у окна, которое ему отдал хост, поэтому до Qt нажатия в области
// вьюпорта просто не доходят - горячая клавиша на стороне PyQt молчала бы
// ровно тогда, когда она нужна. Значит, спрашиваем клавиатуру здесь.
//
// F свободна в раскладке SDK: «использовать» переехало на E.
constexpr int SDK_INSPECT_KEY = SDL_SCANCODE_F;
bool s_inspect_was_down = false;

void SdkInspectHotkey()
{
    if (!SdkMode || !pInput)
        return;

    const bool down = pInput->iGetAsyncKeyState(SDK_INSPECT_KEY);
    const bool pressed = down && !s_inspect_was_down; // только фронт, не удержание
    s_inspect_was_down = down;
    if (!pressed)
        return;

    // Консоль и любое открытое окно забирают клавиатуру себе: там T - это
    // буква, которую человек печатает, а не команда нам.
    if (Console && Console->bVisible)
    {
        SdkTrace("~ sdk inspect: console is open");
        return;
    }
    if (CurrentGameUI() && CurrentGameUI()->TopInputReceiver())
    {
        SdkTrace("~ sdk inspect: a dialog has the input");
        return;
    }

    xrGameActorInspect();
}

// --- правка на ходу -------------------------------------------------------
//
// Держим CapsLock - и мышь на это время принадлежит не камере, а объекту под
// прицелом. Отпустили - всё вернулось игре. Так поставить предмет в кадре можно
// не выходя из игры и не переключая режимов на панели.
//
// Левый Alt. Под мизинцем, левая рука остаётся на WASD - ради этого раньше
// стоял Tab, но Tab в Qt служебная: это клавиша обхода фокуса, и хост забирает
// её раньше обработчика. Стоило фокусу уйти с картинки движка на любое поле
// формы - и Tab уводил его дальше по форме вместо режима правки. Alt такой
// службы не несёт: мост ввода уже отдаёт его как SDL_SCANCODE_LALT.
//
// Работаем через тот же xrGameDragBegin/To, что и панель, поэтому поведение
// совпадает до мелочей. Для этого нужны нормированные координаты курсора,
// которых в игре нет: курсор скрыт. Заводим свой - начинается в центре экрана и
// ходит по дельтам мыши, которые мы у камеры и отбираем.
constexpr int SDK_GRAB_KEY = SDL_SCANCODE_LALT;

bool s_grab_held = false;    // клавиша нажата
bool s_grab_drag = false;    // и ещё зажата кнопка мыши (поворот)
bool s_grab_hold = false;    // предмет висит на луче взгляда

// Что именно в руке. Отдельно от общего выбора, и это не педантизм: панель
// постановки переустанавливает выбор каждую секунду при обновлении списка, и
// зажим, опиравшийся на общий выбор, тут же подменялся её персонажем. Взял
// одного - в руке оказывался другой.
u16 s_grab_id = u16(-1);
float s_grab_dist = 2.f;     // на каком расстоянии он висит


// net102: физган. Схваченная кость рагдолла; u16(-1) означает «жёсткий режим»,
// то есть прежнее поведение для ящиков и всего односоставного.
//
// Рагдолл нельзя носить как ящик. Жёсткий путь переставляет ВСЕ тела скелета
// каждый кадр, а шаг физики тут же тянет их обратно к суставам - зонд это и
// показал: мы ставим габарит 1.38, через десяток кадров он приходит к нам
// уже 0.17. Спор с физикой рагдолл всегда проигрывает.
//
// Физган спорить не пытается. Он цепляет ОДНУ кость и правит только её
// скорость, а остальное висит, качается и соблюдает пределы суставов само -
// потому что ими занимается ODE, а не мы.
u16 s_grab_element = u16(-1);
bool s_grab_mmb_was = false; // фронт средней кнопки

// Что делает колесо, пока предмет в руке. Одно колесо на три задачи, потому что
// свободных осей у мыши больше нет, а нужны все три - и подтянуть, и увеличить,
// и повернуть. Переключается щелчком колеса.
enum : int
{
    SDK_HOLD_DISTANCE = 0,
    SDK_HOLD_SCALE = 1,
    SDK_HOLD_TURN = 2,
    SDK_HOLD_MODES = 3,
};
int s_hold_mode = SDK_HOLD_DISTANCE;

pcstr SdkHoldModeName(int mode)
{
    switch (mode)
    {
    case SDK_HOLD_SCALE: return "scale";
    case SDK_HOLD_TURN: return "turn";
    default: return "distance";
    }
}
float s_grab_nx = 0.5f;
float s_grab_ny = 0.5f;

// Пределы дальности. Ближе полуметра предмет упирается в камеру и загораживает
// собой всё, дальше тридцати - уже не разглядеть, куда именно его ставишь.
constexpr float SDK_HOLD_MIN = 0.5f;
constexpr float SDK_HOLD_MAX = 30.f;

bool SdkGrabAllowed()
{
    if (!SdkMode || !pInput || !g_pGameLevel || !g_actor)
        return false;
    if (Console && Console->bVisible)
        return false;
    if (CurrentGameUI() && CurrentGameUI()->TopInputReceiver())
        return false;
    return true;
}

// Вертикаль - по Shift. Ось передаётся тем же числом, что и с панели: у
// перемещения 1 означает отвесную плоскость, у поворота и масштаба - другую ось.
int SdkGrabAxis()
{
    const bool shift = pInput
        && (pInput->iGetAsyncKeyState(SDL_SCANCODE_LSHIFT)
            || pInput->iGetAsyncKeyState(SDL_SCANCODE_RSHIFT));
    return shift ? 1 : 0;
}

// Определена ниже, рядом с удержанием: гасит физику и анимацию у предмета в
// руке и возвращает их, когда его отпускают.
// net102: какую кость схватили. Берём ближайшую к точке, куда ткнули лучом, -
// как физган: тянешь за ногу, тело идёт ногой вперёд.
u16 SdkGrabPickElement(CPhysicsShell* shell, const Fvector& at)
{
    const u16 elements = shell ? shell->get_ElementsNumber() : 0;
    if (elements < 2)
        return u16(-1);

    u16 best = u16(-1);
    float best_dist = flt_max;
    for (u16 i = 0; i < elements; ++i)
    {
        CPhysicsElement* element = shell->get_ElementByStoreOrder(i);
        if (!element)
            continue;
        Fvector pos;
        element->GetGlobalPositionDynamic(&pos);
        if (!_valid(pos))
            continue;
        const float dist = pos.distance_to_sqr(at);
        if (dist < best_dist)
        {
            best_dist = dist;
            best = i;
        }
    }
    return best;
}

// net102: тяга схваченной кости к точке под курсором.
//
// Не сустав и не телепорт, а заданная скорость: расстояние до цели делим на
// время, за которое хотим его пройти. Получается пружина без пружины - кость
// догоняет курсор и останавливается на нём, потому что у цели расстояние, а
// значит и скорость, обращается в ноль.
//
// Потолок скорости обязателен: рывок мыши на десять метров без него
// превращается в выстрел телом сквозь стену.
void SdkRagdollPull(CPhysicsShell* shell, u16 element_index, const Fvector& target)
{
    CPhysicsElement* element = shell ? shell->get_ElementByStoreOrder(element_index) : nullptr;
    if (!element)
        return;

    // Тела ODE засыпают, когда долго стоят на месте. Спящее не отреагирует на
    // скорость, поэтому будим каждый кадр - в отличие от жёсткого пути, где
    // будить было нельзя, тут никто с нами не спорит.
    shell->Enable();

    Fvector pos;
    element->GetGlobalPositionDynamic(&pos);
    if (!_valid(pos))
        return;

    Fvector delta;
    delta.sub(target, pos);
    const float dist = delta.magnitude();

    Fvector velocity;
    velocity.set(0.f, 0.f, 0.f);
    if (dist > EPS_S)
    {
        const float reach_time = 0.1f; // за сколько секунд хотим дойти
        float speed = dist / reach_time;
        const float speed_limit = 15.f; // метров в секунду
        if (speed > speed_limit)
            speed = speed_limit;
        velocity.mul(delta, speed / dist);
    }
    element->set_LinearVel(velocity);

    // Схваченную кость держим и по повороту - иначе тело крутится вокруг точки
    // захвата, как рыба на крючке. Остальные кости не трогаем: их болтанка и
    // есть то, ради чего всё затевалось.
    element->set_AngularVel(Fvector().set(0.f, 0.f, 0.f));
}

void SdkHoldQuiet(CGameObject* object, bool quiet);

void SdkGrabStop()
{
    if (s_grab_drag)
    {
        xrGameDragEnd();
        s_grab_drag = false;
    }

    // Отпустили - вернули физику и анимацию. Без этого сталкер остался бы
    // стоять замороженным навсегда, а ящик - висеть в воздухе.
    if (s_grab_hold)
    {
        if (s_grab_id != u16(-1) && g_pGameLevel)
        {
            // net102: физган оболочку не усыплял, значит и будить нечего -
            // отпустить рагдолл означает просто перестать его тянуть.
            if (CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(s_grab_id)))
                if (s_grab_element == u16(-1))
                    SdkHoldQuiet(object, false);
        }
        s_grab_hold = false;
    }
    s_grab_element = u16(-1); // net102
    s_grab_id = u16(-1);
}

// Предмет висит на луче взгляда, как в Half-Life или Penumbra: не на плоскости,
// а на сфере вокруг игрока. Отсюда всё, чего не хватало плоскостному
// перетаскиванию, - предмет тянется за тобой, когда идёшь; поднимается, когда
// поднимаешь прицел; уходит вдаль по колесу.
//
// Экранная точка при этом заморожена в той, где по предмету кликнули: мышь во
// время удержания снова принадлежит камере, и предмет держится там же, где
// оказался в руке. Поворот взгляда двигает его вместе с миром, а не по экрану.
// Бросок. Предмет отпускается и получает толчок от камеры - как в Amnesia,
// где брошенное летит туда, куда смотришь, а не падает под ноги.
void SdkGrabThrow()
{
    CGameObject* object = (s_grab_id == u16(-1) || !g_pGameLevel)
        ? nullptr
        : smart_cast<CGameObject*>(Level().Objects.net_Find(s_grab_id));
    s_grab_hold = false;
    const bool was_ragdoll = s_grab_element != u16(-1); // net102
    s_grab_element = u16(-1);
    if (!object)
        return;

    if (!was_ragdoll)
        SdkHoldQuiet(object, false);

    // Пришпиливание снимаем: брошенное должно лететь, а пришпиленному кадровый
    // хук каждый кадр возвращает XFORM и никакой полёт невозможен.
    if (const auto it = s_edits.find(object->ID()); it != s_edits.end())
        it->second.pinned = false;

    // net130: бросок должен уносить на одно расстояние независимо от веса.
    // Для жёстких тел это уже так: set_LinearVel задаёт СКОРОСТЬ, а не импульс,
    // и CPHShell::set_LinearVel раздаёт её всем элементам оболочки. А вот у
    // живого существа физической оболочки нет вовсе - оно ходит контроллером
    // персонажа (CPHMovementControl), m_pPhysicsShell у него пуст. Поэтому
    // бросок живого до сих пор не делал РОВНО НИЧЕГО: проверка ниже не
    // проходила, объект просто падал под ноги. Это и выглядело как "тяжёлое
    // кинуть невозможно".
    //
    // Контроллер принимает импульс, то есть массу на скорость. Массу спрашиваем
    // у него же - получается та же скорость, что и у бочки. Тот же приём уже
    // применён в NoGravityZone.cpp:60.
    CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object);
    CPhysicsShell* shell = holder ? holder->PPhysicsShell() : nullptr;

    Fvector push;
    push.set(Device.vCameraDirection).mul(g_sdk_throw_speed); // метров в секунду

    pcstr how = "no physics";
    float mass = 0.f;

    if (shell && shell->isActive())
    {
        shell->Enable();
        shell->set_LinearVel(push);
        how = "shell";
    }
    else if (holder)
    {
        CCharacterPhysicsSupport* support = holder->character_physics_support();
        CPHMovementControl* movement = support ? support->movement() : nullptr;
        if (movement)
        {
            mass = movement->GetMass();
            if (mass < EPS_L)
                mass = 100.f; // масса не задана - считаем как за человека
            movement->ApplyImpulse(Device.vCameraDirection, mass * g_sdk_throw_speed);
            how = "character";
        }
    }

    SdkTrace("~ sdk grab: dropped [%d] via %s, speed %.1f m/s, mass %.1f", object->ID(), how,
        g_sdk_throw_speed, mass);
}

// Щелчок колеса переключает то, что колесо делает. Читаем кнопку напрямую у
// ввода, а не через игровую команду: средняя кнопка в раскладке не привязана
// ни к чему, и никакого cmd для неё в IR_OnKeyboardPress не приходит.
void SdkGrabModeHotkey()
{
    const bool down = s_grab_held && pInput && pInput->iGetAsyncKeyState(MOUSE_3);
    const bool pressed = down && !s_grab_mmb_was;
    s_grab_mmb_was = down;
    if (!pressed)
        return;

    s_hold_mode = (s_hold_mode + 1) % SDK_HOLD_MODES;
    SdkTrace("~ sdk grab: wheel = %s", SdkHoldModeName(s_hold_mode));
}

// Пока предмет в руке, он не должен жить своей жизнью. Иначе получается
// перетягивание каната: физика роняет ящик, ИИ уводит сталкера, а мы каждый
// кадр возвращаем их обратно - и это видно как мерцание. Оно же скрывало
// масштаб: размер ложился в XFORM, а следующий шаг физики его затирал, и
// увеличенным предмет становился только после броска.
// Зовётся РОВНО дважды на захват: один раз при взятии, один раз при отпускании.
// Не каждый кадр. Каждый кадр было ошибкой: xrGameNpcFreeze заново отбирает у
// персонажа логику и чистит очередь действий, и делать это шестьдесят раз в
// секунду - само по себе источник дёрганья, ровно того, которое мы и лечили.
void SdkHoldQuiet(CGameObject* object, bool quiet)
{
    if (CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object))
    {
        if (CPhysicsShell* shell = holder->PPhysicsShell())
        {
            if (shell->isActive())
            {
                if (quiet)
                    shell->Disable();
                else
                    shell->Enable();
            }
        }
    }

    // Живых замораживаем целиком - тем же путём, что и кнопка «заморозить» на
    // вкладке постановки. Одного SdkApplyFreeze мало: он выставляет скорость
    // блендов один раз, а ИИ ставит свою анимацию следующим же кадром и всё
    // возвращает. Отсюда и мерцание - персонаж дёргался между своей анимацией
    // и нашим положением. Работает только полный путь: отобрать логику,
    // очистить очередь действий и попасть в s_frozen, который кадровый хук
    // перезамораживает каждый кадр.
    if (CEntityAlive* alive = smart_cast<CEntityAlive*>(object))
    {
        if (alive->g_Alive())
        {
            // Два запрета, а не три. Заморозку блендов отсюда убрал: она
            // останавливает смешивание анимаций там, где его застали, и если
            // персонаж был на переходе между позами, скелет так и остаётся
            // недосмешанным - модель выглядит скрюченной. Для неподвижности она
            // не нужна: мозг уже молчит, новых анимаций никто не ставит, а
            // текущая доигрывает и замирает сама.
            //
            // Остаются два. Удержание останавливает мышление - ИИ больше не
            // выбирает маршрут. И главный, физическое тело.
            //
            // Лог показал это прямо. При неподвижной мыши want не менялся, а
            // pos гулял от кадра к кадру: по Y примерно на 0.6 - это падение
            // под тяжестью, - и по X ровно на 0.72, что есть сумма радиусов
            // двух капсул. То есть контроллер персонажа каждый кадр отталкивал
            // тело от игрока и тянул вниз, а мы возвращали его обратно. Мерцание
            // - это и был спор двух записей, наша и физики, кадр через кадр.
            //
            // Ни мышление, ни анимация к этому отношения не имели, потому
            // предыдущие две правки его и не убрали.
            if (CCharacterPhysicsSupport* physics = alive->character_physics_support())
            {
                if (CPHMovementControl* movement = physics->movement())
                {
                    if (quiet)
                        movement->DisableCharacter();
                    else
                        movement->EnableCharacter();
                }
            }

            xrGameSdkHold(object->ID(), quiet);
        }
    }
}

void SdkGrabHoldFrame()
{
    if (!s_grab_hold || !s_grab_held)
        return;

    CGameObject* object = (s_grab_id == u16(-1) || !g_pGameLevel)
        ? nullptr
        : smart_cast<CGameObject*>(Level().Objects.net_Find(s_grab_id));
    if (!object)
    {
        s_grab_hold = false;
        return;
    }

    Fvector origin, direction;
    if (!SdkViewportRay(s_grab_nx, s_grab_ny, origin, direction))
        return;

    Fvector target;
    target.mad(origin, direction, s_grab_dist);

    // net102: рагдолл ведём тягой за схваченную кость и на жёсткий путь не
    // сворачиваем вовсе - ни XFORM, ни переноса тел, ни спора с физикой.
    if (s_grab_element != u16(-1))
    {
        CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object);
        CPhysicsShell* shell = holder ? holder->PPhysicsShell() : nullptr;
        if (shell && shell->isActive() && s_grab_element < shell->get_ElementsNumber())
        {
            SdkRagdollPull(shell, s_grab_element, target);
            return;
        }
        s_grab_element = u16(-1); // оболочки не стало - дальше как обычно
    }

    SdkEdit& edit = SdkEditOf(object);

    // Heading ДО нашей записи - то, что движок оставил после прошлого кадра.
    float before_h, before_p, before_b;
    object->XFORM().getHPB(before_h, before_p, before_b);

    SdkApplyTransform(object, edit, target);

    // Диагностика мерцания. Четыре числа отвечают на вопрос, который иначе
    // решается только гаданием: спорит ли кто-то с нами за положение объекта, и
    // если да, то на каком уровне.
    //
    //   want  - куда мы его ставим;
    //   pos   - где он оказался ПОСЛЕ нашей записи;
    //   bone  - где на самом деле рисуется корень скелета. Расхождение с pos
    //           означает, что модель уводит корневое движение анимации, а не
    //           чужая запись в XFORM;
    //   held  - дошёл ли до объекта запрет думать.
    static u32 s_hold_report = 0;
    if (Device.dwTimeGlobal - s_hold_report > 250)
    {
        s_hold_report = Device.dwTimeGlobal;
        // drift - расхождение между тем, куда мы поставили, и тем, где объект
        // оказался. Ноль означает, что запись дошла и спорить больше некому.
        const float drift = object->Position().distance_to(target);
        SdkTrace("~ sdk hold: [%d] want %.2f %.2f %.2f | pos %.2f %.2f %.2f | drift %.2f | held=%d | frame=%u rendered=%u skipped=%u",
            object->ID(), target.x, target.y, target.z,
            object->Position().x, object->Position().y, object->Position().z,
            drift, xrGameSdkHeld(object->ID()) ? 1 : 0,
            Device.dwFrame, Device.dwRenderedFrames, Device.dwSkippedFrames);

        // Поворот - три угла, которые отвечают на вопрос «кто крутит»:
        //   want   - что задано колесом (edit.angles.y);
        //   after  - heading XFORM сразу после нашей записи;
        //   before - heading XFORM В НАЧАЛЕ этого кадра, то есть то, что
        //            движок оставил после нашей прошлой записи. Если before не
        //            равен after прошлого кадра - между кадрами матрицу
        //            переписали;
        //   bone   - heading корневой кости в мире. Расхождение с after при
        //            совпадающих before/after означает, что матрица наша, а
        //            картинку уводит анимация.
        float after_h, after_p, after_b;
        object->XFORM().getHPB(after_h, after_p, after_b);
        float bone_h = 0.f;
        if (IKinematics* K = smart_cast<IKinematics*>(object->Visual()))
        {
            Fmatrix root;
            root.mul_43(object->XFORM(), K->LL_GetTransform(K->LL_GetBoneRoot()));
            float bp, bb;
            root.getHPB(bone_h, bp, bb);
        }
        SdkTrace("~ sdk hold: [%d] yaw want %.1f | before %.1f | after %.1f | bone %.1f | rotated=%d",
            object->ID(), rad2deg(edit.angles.y), rad2deg(before_h), rad2deg(after_h),
            rad2deg(bone_h), edit.rotated ? 1 : 0);
    }
}

void SdkGrabHotkey()
{
    const bool down = SdkGrabAllowed() && pInput->iGetAsyncKeyState(SDK_GRAB_KEY);
    if (down == s_grab_held)
        return;

    s_grab_held = down;
    if (down)
    {
        // Берём то, во что смотрим. Курсор всегда стартует из центра экрана:
        // прицел и есть указатель, пока мышь не сдвинули.
        s_grab_nx = 0.5f;
        s_grab_ny = 0.5f;

        u32 id = 0;
        float at[3] = {};
        if (xrGamePick(s_grab_nx, s_grab_ny, &id, at) && id != u32(-1))
        {
            xrGameSelect(id);
        }
        else
        {
            xrGameSelect(u32(-1));
        }
        return;
    }

    // Отпустили - снимаем и рамку. Она часть режима правки, и оставаться в
    // кадре после выхода из него ей нечего: этот режим существует ровно ради
    // того, чтобы снимать не выходя из игры.
    SdkGrabStop();
    xrGameSelect(u32(-1));
}

// В игре указателя нет, а виртуальный, по которому мы ведём перетаскивание, до
// сих пор был невидим: человек двигал мышь и не знал, куда показывает. Рисуем
// метку в мировой точке под курсором, на двух метрах от камеры - она всегда
// перед глазами и всегда в кадре.
//
// Рисуем именно DrawSelectionBoxShaded, а не DrawLine: шейдер выставляет только
// он, а голые линии без шейдера в этом движке не появляются вовсе - на этом уже
// один раз потерян день с рамкой выделения.
void SdkDrawGrabCursor()
{
    if (!s_grab_held || !GEnv.DU)
        return;

    Fvector origin, direction;
    if (!SdkViewportRay(s_grab_nx, s_grab_ny, origin, direction))
        return;

    // Пока предмет в руке, метка едет вместе с ним: она должна показывать, где
    // он окажется, а не висеть на постоянных двух метрах перед лицом.
    Fvector at;
    at.mad(origin, direction, s_grab_hold ? s_grab_dist : 2.0f);

    Fbox mark;
    const float arm = 0.01f * (s_grab_hold ? s_grab_dist : 2.0f);
    mark.setb(at, Fvector().set(arm, arm, arm));
    GEnv.DU->DrawSelectionBoxShaded(mark, (s_grab_drag || s_grab_hold) ? 0xFFFFC040 : 0xFFFFFFFF);
}

void SdkBoreWatchdog()
{
    if (!s_bore_deadline || Device.dwTimeGlobal < s_bore_deadline)
        return;
    s_bore_deadline = 0;

    if (!xrGameActorReady())
        return;

    CHudItem* item = smart_cast<CHudItem*>(g_actor->inventory().ActiveItem());
    if (item && item->GetState() == CHUDState::eBore)
    {
        SdkTrace("~ sdk inspect: bore did not end by itself, back to idle");
        item->SwitchState(CHUDState::eIdle);
    }
}
} // namespace

void __cdecl xrGameSdkFrame()
{
    if (!g_pGameLevel)
        return;

    SdkNetFlush(false); // net87: накопленные правки - клиентам, не чаще 10 раз в секунду
    SdkLightNetFlush(false); // net91: и состояние ламп SDK, тем же темпом
    SdkInspectHotkey();
    SdkGrabHotkey();
    SdkGrabModeHotkey();
    SdkGrabHoldFrame();
    SdkBoreWatchdog();
    SdkVoicesFollow();

    // Раз в секунду - состояние движения каждого одолженного. Отвечает на
    // «стоит и не идёт»: есть ли приказ в очереди, какой тип пути и движения
    // у менеджера, включён ли персонаж в физике, есть ли актуальный путь.
    {
        static u32 s_move_report = 0;
        if (Device.dwTimeGlobal - s_move_report > 1000)
        {
            s_move_report = Device.dwTimeGlobal;
            for (u16 id : s_held)
            {
                CScriptGameObject* so = SdkFindObject(id);
                CAI_Stalker* stalker = so ? SdkAsStalker(so) : nullptr;
                if (!stalker)
                    continue;
                CScriptEntityAction* current = stalker->GetCurrentAction();
                CPHMovementControl* control = stalker->character_physics_support()
                    ? stalker->character_physics_support()->movement() : nullptr;
                SdkTrace("~ sdk move: [%u] queue=%u move_pending=%d path=%d mtype=%d enabled=%d char=%d actual=%d ctrl=%d dist=%.1f",
                    u32(id), stalker->GetActionCount(),
                    (current && !current->m_tMovementAction.m_bCompleted) ? 1 : 0,
                    int(stalker->movement().path_type()), int(stalker->movement().movement_type()),
                    stalker->movement().enabled() ? 1 : 0,
                    (control && control->IsCharacterEnabled()) ? 1 : 0,
                    stalker->movement().actual() ? 1 : 0,
                    stalker->GetScriptControl() ? 1 : 0,
                    current ? current->m_tMovementAction.m_tDestinationPosition.distance_to(stalker->Position()) : -1.f);
                // Руки: что в них сейчас, какую цель держит планировщик предметов
                // и есть ли у него план до неё. Отвечает на «в руки не берёт»:
                // цель не та (кто-то её сменил), либо цель та, а плана нет.
                {
                    const CObjectHandlerPlanner& planner = stalker->CObjectHandler::planner();
                    const CInventoryItem* active = stalker->inventory().ActiveItem();
                    const auto& conditions = planner.target_state().conditions();
                    const u32 goal = conditions.empty() ? u32(-1) : u32(conditions.back().condition());
                    SdkTrace("~ sdk hands: [%u] active=%s goal=%u (item %u, state %u) plan=%u current=%u init=%d",
                        u32(id), active ? active->object().cName().c_str() : "-",
                        goal, goal >> 16, goal & 0xffff,
                        u32(planner.solution().size()), u32(planner.current_action_id()),
                        planner.initialized() ? 1 : 0);
                    // Слоты: план стоит на «show» и не двигается - значит, предмет
                    // не попадает в слот или слот не активируется. Смотрим, что
                    // в базовом слоте предмета, какой слот активен/следующий,
                    // заблокирован ли слот и пускает ли туда CanPutInSlot.
                    const u16 goalItemId = u16(goal >> 16);
                    if (goalItemId != u16(-1))
                    {
                        IGameObject* goalObject = Level().Objects.net_Find(goalItemId);
                        CInventoryItem* goalItem = goalObject ? smart_cast<CInventoryItem*>(goalObject) : nullptr;
                        if (goalItem)
                        {
                            const CInventory& inv = stalker->inventory();
                            const u16 base = goalItem->BaseSlot();
                            const CInventoryItem* inSlot = (base != NO_ACTIVE_SLOT) ? inv.ItemFromSlot(base) : nullptr;
                            SdkTrace("~ sdk slots: [%u] item=%s base=%u in_slot=%s active_slot=%d next_slot=%d blocked=%d can_put=%d in_ruck=%d in_belt=%d parent=%u",
                                u32(id), goalItem->object().cName().c_str(), u32(base),
                                inSlot ? inSlot->object().cName().c_str() : "-",
                                int(s16(inv.GetActiveSlot())), int(s16(inv.GetNextActiveSlot())),
                                (base != NO_ACTIVE_SLOT && inv.IsSlotBlocked(goalItem)) ? 1 : 0,
                                (base != NO_ACTIVE_SLOT && inv.CanPutInSlot(goalItem, base)) ? 1 : 0,
                                inv.InRuck(goalItem) ? 1 : 0, inv.InBelt(goalItem) ? 1 : 0,
                                goalItem->object().H_Parent() ? u32(goalItem->object().H_Parent()->ID()) : u32(-1));
                        }
                    }
                }
            }
        }
    }

    for (auto it = s_frozen.begin(); it != s_frozen.end();)
    {
        CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(it->first));
        if (!object)
        {
            it = s_frozen.erase(it);
            continue;
        }
        SdkApplyFreeze(object, 0.f);
        ++it;
    }

    if (s_edits.empty())
        return;

    for (auto it = s_edits.begin(); it != s_edits.end();)
    {
        CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(it->first));
        if (!object)
        {
            it = s_edits.erase(it); // объект выгрузился вместе с уровнем
            continue;
        }

        SdkEdit& edit = it->second;
        if (edit.pinned)
        {
            // Позиция берётся из таблицы, а не у объекта: спрашивать объект
            // означало бы каждый кадр соглашаться с тем, куда его увели.
            const Fmatrix transform = SdkComposeTransform(edit, edit.position);
            object->XFORM().set(transform);
            object->spatial_move();

            // Физику усыпляем и ставим следом. Без этого тело продолжает падать
            // и сталкивать за собой видимую модель, а Disable() без SetTransform
            // засыпает там, где было.
            CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object);
            CPhysicsShell* shell = holder ? holder->PPhysicsShell() : nullptr;
            if (shell && shell->isActive())
            {
                shell->SetTransform(transform, mh_unspecified);
                shell->Disable();
            }
        }
        else if (!edit.scale.similar(Fvector().set(1.f, 1.f, 1.f), EPS_L))
        {
            // Масштаб держим всегда: движок его нигде не хранит и затирает
            // XFORM каждым кадром.
            //
            // Но поворот берём ЖИВОЙ, из текущего XFORM, а не из записи правки.
            // Из записи было ошибкой: у незакреплённого объекта угол там
            // застывает на момент правки, и увеличенный монстр бежал, повернув
            // морду в старую сторону - со стороны это выглядит как бег задом.
            // Место ему выбирает ИИ, направление тоже; наше дело здесь только
            // размер.
            Fmatrix live = object->XFORM();

            // Нормируем базис: масштаб мог остаться в нём с прошлого кадра, и
            // без нормировки он умножался бы сам на себя, раздувая объект.
            live.i.normalize_safe(Fvector().set(1.f, 0.f, 0.f));
            live.j.normalize_safe(Fvector().set(0.f, 1.f, 0.f));
            live.k.normalize_safe(Fvector().set(0.f, 0.f, 1.f));

            live.i.mul(edit.scale.x);
            live.j.mul(edit.scale.y);
            live.k.mul(edit.scale.z);
            object->XFORM().set(live);
            SdkScaleAttachments(object, edit.scale);
        }
        ++it;
    }
}

// Перехватчики ввода актёра. Зовутся из первых строк CActor::IR_On*, и пока
// держится CapsLock, отвечают true - то есть съедают событие. Иначе мышь
// одновременно и тащила бы объект, и вертела камеру, а это нерабочее сочетание:
// объект уезжает за экран быстрее, чем на него успеваешь посмотреть.
bool __cdecl xrGameSdkGrabMouse(int dx, int dy)
{
    if (!s_grab_held)
        return false;

    // Пока предмет в руке, мышь снова принадлежит камере: именно поворот
    // взгляда и должен его двигать - вверх, вниз, в сторону. Курсор при этом
    // стоит там, где по предмету кликнули, и предмет держится в этой точке
    // экрана.
    if (s_grab_hold)
        return false;

    // Дельты - в доли экрана. Делим на размер вьюпорта, а не на константу:
    // пресеты разрешения меняют его в разы, и жёсткий коэффициент означал бы
    // разную чувствительность на 720p и на 1440p.
    const float width = Device.dwWidth ? float(Device.dwWidth) : 1.f;
    const float height = Device.dwHeight ? float(Device.dwHeight) : 1.f;
    s_grab_nx += float(dx) / width;
    s_grab_ny += float(dy) / height;
    clamp(s_grab_nx, 0.f, 1.f);
    clamp(s_grab_ny, 0.f, 1.f);

    if (s_grab_drag)
        xrGameDragTo(s_grab_nx, s_grab_ny, nullptr);
    return true;
}

bool __cdecl xrGameSdkGrabWheel(float y)
{
    // Диагностика колеса. Печатается на КАЖДЫЙ щелчок, дошедший до актёра, ещё
    // до отсева - чтобы «поворот не работает» разложился на один из ответов:
    // колесо не доходит вовсе (строк нет), доходит без зажатой клавиши
    // (held=0), приходит по нулевой оси (y=0) или доходит и правит не тот
    // объект (см. вторую строку ниже).
    SdkTrace("~ sdk wheel: y=%.1f held=%d hold=%d mode=%s",
        y, s_grab_held ? 1 : 0, s_grab_hold ? 1 : 0, SdkHoldModeName(s_hold_mode));

    if (!s_grab_held || fis_zero(y))
        return false;

    // В руке правим то, что В РУКЕ, а не то, что выбрано в панели.
    //
    // Это разные вещи, и у самого зажима этот урок уже усвоен - ради него и
    // заведён s_grab_id: панель переустанавливает выбор при обновлении списка,
    // и опора на общий выбор означает «взял одного, крутишь другого». В колесе
    // правку тогда не сделали, и поворот с масштабом уходили не туда. А с тех
    // пор как панель перестала выбирать первую строку сама, выбранного часто
    // нет вовсе - и колесо переставало делать хоть что-нибудь.
    CGameObject* object = nullptr;
    if (s_grab_hold && s_grab_id != u16(-1) && g_pGameLevel)
        object = smart_cast<CGameObject*>(Level().Objects.net_Find(s_grab_id));
    if (!object)
        object = SdkSelectedObject();

    SdkTrace("~ sdk wheel: target=%u (held=%u, selected=%u)",
        object ? object->ID() : u32(-1), u32(s_grab_id),
        SdkSelectedObject() ? SdkSelectedObject()->ID() : u32(-1));

    // В руке колесо делает то, что выбрано щелчком по нему же: подтянуть,
    // изменить размер или повернуть. Свободной рукой - всегда размер.
    const int mode = s_grab_hold ? s_hold_mode : SDK_HOLD_SCALE;

    if (mode == SDK_HOLD_DISTANCE)
    {
        s_grab_dist *= exp(y * 0.12f);
        clamp(s_grab_dist, SDK_HOLD_MIN, SDK_HOLD_MAX);
        return true;
    }

    if (!object)
        return true; // клавиша держится - колесо всё равно не игре

    SdkEdit& edit = SdkEditOf(object);

    if (mode == SDK_HOLD_TURN)
    {
        // Щелчок - двадцать градусов вокруг вертикали: столько, чтобы за
        // полтора оборота колеса объект сделал полный круг.
        SdkRefreshAngles(object, edit);
        edit.rotated = true;
        edit.angles.y = angle_normalize_signed(edit.angles.y + y * deg2rad(20.f));
        SdkTrace("~ sdk wheel: turn -> yaw %.1f deg", rad2deg(edit.angles.y));
    }
    else
    {
        // Один щелчок - десять процентов. Экспонента, а не сложение: так шаг
        // одинаков и при увеличении, и при уменьшении, и цепочка щелчков
        // туда-обратно возвращает исходный размер.
        edit.scale.mul(exp(y * 0.1f));
        clamp(edit.scale.x, 0.05f, 20.f);
        clamp(edit.scale.y, 0.05f, 20.f);
        clamp(edit.scale.z, 0.05f, 20.f);
    }

    // Пока предмет в руке, его положение всё равно перепишет SdkGrabHoldFrame -
    // здесь важно только то, что размер и угол легли в запись правки.
    SdkApplyTransform(object, edit, object->Position(), false);
    return true;
}

bool __cdecl xrGameSdkGrabCommand(int cmd, bool press)
{
    if (!s_grab_held)
        return false;

    // Правая держит, левая бросает - как в Amnesia и Penumbra. Раскладка не
    // случайная: держат дольше, чем бросают, а правая кнопка под указательным
    // пальцем не устаёт. Остальное просто съедается: «случайно выстрелил в
    // кадре» - самая дорогая из возможных случайностей.
    if (cmd == kWPN_ZOOM)
    {
        if (!press)
        {
            SdkGrabStop();
            return true;
        }

        SdkGrabStop();

        // Берём то, что под курсором, а не то, куда смотрит прицел.
        u32 id = 0;
        float at[3] = {};
        // Луч попадает и в стену, и в пол - в геометрию уровня, за которой
        // никакого объекта нет, и тогда id приходит равным u32(-1). Раньше мы
        // на это «брали пустоту»: в логе появлялось holding [4294967295], а в
        // руке не оказывалось ничего.
        if (!xrGamePick(s_grab_nx, s_grab_ny, &id, at) || id == u32(-1))
        {
            xrGameSelect(u32(-1));
            SdkTrace("~ sdk grab: nothing to take under the cursor");
            return true;
        }
        xrGameSelect(id);
        s_grab_id = u16(id);

        // Держим на том расстоянии, на котором предмет и был: рука не дёргает
        // его к себе и не отбрасывает - он просто перестаёт падать.
        CGameObject* object = smart_cast<CGameObject*>(Level().Objects.net_Find(s_grab_id));
        s_grab_dist = object ? Device.vCameraPosition.distance_to(object->Position()) : 2.f;
        clamp(s_grab_dist, SDK_HOLD_MIN, SDK_HOLD_MAX);
        s_grab_hold = true;

        // net102: труп со скелетом берём физганом, всё остальное - как раньше.
        // Живых сюда не пускаем: у них свой путь с контроллером персонажа, и
        // тянуть за кость живого сталкера значит спорить уже с ним.
        s_grab_element = u16(-1);
        if (object)
        {
            CPhysicsShellHolder* grab_holder = smart_cast<CPhysicsShellHolder*>(object);
            CPhysicsShell* grab_shell = grab_holder ? grab_holder->PPhysicsShell() : nullptr;
            const CEntityAlive* grab_alive = smart_cast<const CEntityAlive*>(object);
            const bool corpse = grab_alive && !grab_alive->g_Alive();
            if (corpse && grab_shell && grab_shell->isActive() && grab_shell->get_ElementsNumber() > 1)
            {
                Fvector hit;
                hit.set(at[0], at[1], at[2]);
                s_grab_element = SdkGrabPickElement(grab_shell, hit);
            }
        }

        if (object)
        {
            if (s_grab_element == u16(-1))
            {
                SdkHoldQuiet(object, true);
            }
            else
            {
                // Физгану усыплять оболочку нельзя - он ею и живёт. И
                // пришпиливание снимаем: закреплённому объекту кадровый хук
                // возвращает XFORM каждый кадр, а это ровно тот жёсткий путь,
                // от которого мы уходим.
                if (const auto it = s_edits.find(object->ID()); it != s_edits.end())
                    it->second.pinned = false;
                SdkTrace("~ sdk grab: ragdoll mode, element %u grabbed", u32(s_grab_element));
            }
        }
        SdkTrace("~ sdk grab: holding [%u] at %.1f m, wheel = %s", id, s_grab_dist,
            SdkHoldModeName(s_hold_mode));
        return true;
    }

    if (cmd == kWPN_FIRE)
    {
        if (press && s_grab_hold)
            SdkGrabThrow();
        return true;
    }

    return true;
}

bool __cdecl xrGameSdkGrabbing()
{
    return s_grab_held;
}

// Fun Mod. Флаг живёт здесь, а читают его Actor_Movement, ActorInput и
// ActorCondition - по одной проверке в каждой точке, где игра ограничивает
// движение ради выживания. Съёмке эти ограничения только мешают, а здоровье
// при этом остаётся настоящим: God Mode для другого.
bool s_fun_mode = false;

bool __cdecl xrGameFunMode()
{
    return s_fun_mode;
}

void __cdecl xrGameSetFunMode(bool on)
{
    s_fun_mode = on;

    // Свободный режим - не бессмертие, и включаться вместе с ним он не должен.
    // Здоровье в нём настоящее, в этом вся его суть; если g_god остался с
    // прошлого раза, он делает режим неотличимым от God Mode и прячет то, ради
    // чего его включали.
    if (on && Console)
        Console->Execute("g_god off");

    SdkTrace("~ sdk: fun mode %s", on ? "on" : "off");
}

bool __cdecl xrGameDragBegin(float nx, float ny, int mode, int axis)
{
    s_dragging = false;

    CGameObject* object = SdkSelectedObject();
    if (!object || !g_pGameLevel)
        return false;

    s_drag_mode = mode;
    s_drag_axis = axis;
    s_drag_nx = nx;
    s_drag_ny = ny;
    s_drag_start = object->Position();

    // Одна строка на захват, а не на каждое движение мыши: по ней видно, с чем
    // мы имеем дело, когда объект «возвращается назад». Оболочка, пришпиливание
    // и живость - три разных причины, и снаружи они неразличимы.
    {
        CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object);
        CPhysicsShell* shell = holder ? holder->PPhysicsShell() : nullptr;
        const CEntityAlive* alive = smart_cast<const CEntityAlive*>(object);
        SdkTrace("~ sdk drag: [%d] %s | shell=%s | alive=%d | mode=%d axis=%d",
            object->ID(), object->cName().c_str(),
            !shell ? "none" : (shell->isActive() ? "active" : "inactive"),
            (alive && alive->g_Alive()) ? 1 : 0, mode, axis);
    }

    SdkEdit& edit = SdkEditOf(object);
    SdkRefreshAngles(object, edit);
    s_drag_edit = edit;

    // Плоскость захвата нужна только перемещению: поворот и масштаб считают по
    // смещению курсора и от геометрии сцены не зависят.
    if (mode == 0)
    {
        s_drag_normal = SdkDragNormal(axis);

        Fvector origin, direction;
        if (!SdkViewportRay(nx, ny, origin, direction))
            return false;
        if (!SdkRayPlane(origin, direction, s_drag_start, s_drag_normal, s_drag_grab))
            return false;
    }

    s_dragging = true;
    return true;
}

bool __cdecl xrGameDragTo(float nx, float ny, float* out9)
{
    CGameObject* object = SdkSelectedObject();
    if (!s_dragging || !object)
        return false;

    Fvector position = object->Position();
    SdkEdit& edit = SdkEditOf(object);

    switch (s_drag_mode)
    {
    case 0: // перемещение
    {
        Fvector origin, direction;
        if (!SdkViewportRay(nx, ny, origin, direction))
            return false;

        Fvector at;
        if (!SdkRayPlane(origin, direction, s_drag_start, s_drag_normal, at))
            return false;

        Fvector delta;
        delta.sub(at, s_drag_grab);

        // Горизонтальная плоскость и так даёт только X/Z. Отвесная даёт две
        // свободы, но ось Y - единственная, ради которой её включают.
        if (s_drag_axis != 0)
            delta.set(0.f, delta.y, 0.f);

        position.add(s_drag_start, delta);
        break;
    }

    case 1: // поворот: проход курсора во всю ширину вьюпорта = полный оборот
    {
        const float turn = (nx - s_drag_nx) * PI_MUL_2;
        edit.rotated = true;
        edit.angles = s_drag_edit.angles;
        if (s_drag_axis == 1)
            edit.angles.x = angle_normalize_signed(s_drag_edit.angles.x + turn);
        else if (s_drag_axis == 2)
            edit.angles.z = angle_normalize_signed(s_drag_edit.angles.z + turn);
        else
            edit.angles.y = angle_normalize_signed(s_drag_edit.angles.y + turn);
        break;
    }

    case 2: // масштаб: вверх - крупнее, экспоненциально, чтобы шаг был ровным
    {
        const float factor = exp((s_drag_ny - ny) * 3.f);
        edit.scale = s_drag_edit.scale;
        if (s_drag_axis == 1)
            edit.scale.x = s_drag_edit.scale.x * factor;
        else if (s_drag_axis == 2)
            edit.scale.y = s_drag_edit.scale.y * factor;
        else if (s_drag_axis == 3)
            edit.scale.z = s_drag_edit.scale.z * factor;
        else
            edit.scale.mul(s_drag_edit.scale, factor);

        clamp(edit.scale.x, 0.05f, 20.f);
        clamp(edit.scale.y, 0.05f, 20.f);
        clamp(edit.scale.z, 0.05f, 20.f);
        break;
    }

    default: return false;
    }

    SdkApplyTransform(object, edit, position, s_drag_mode != 2);

    if (out9)
    {
        out9[0] = position.x;      out9[1] = position.y;      out9[2] = position.z;
        out9[3] = rad2deg(edit.angles.x);
        out9[4] = rad2deg(edit.angles.y);
        out9[5] = rad2deg(edit.angles.z);
        out9[6] = edit.scale.x;    out9[7] = edit.scale.y;    out9[8] = edit.scale.z;
    }
    return true;
}

// net87: правка SDK, пришедшая с хоста. Применяем ровно тем же кодом, каким
// хост применил свою: SdkApplyTransform умеет и ящик с физической оболочкой, и
// труп-рэгдолл, и живого, и знает, что масштаб дописывается в XFORM после
// физики. Визуал - через ту же смену модели, что и в SDK.
bool __cdecl xrGameSdkApplyRemoteEdit(u32 id, const Fvector& position, const Fvector& angles, const Fvector& scale,
    bool pinned, bool with_transform, pcstr visual)
{
    CGameObject* object = SdkGameObject(id);
    if (!object)
        return false;

    if (visual && *visual && 0 != xr_strcmp(object->cNameVisual().c_str(), visual))
    {
        // Тот же путь, что у SDK: у актёра переопределённый ChangeVisual, у
        // остальных - смена имени и перепривязка анимаций.
        xrGameNpcSetVisual(id, visual);
        object = SdkGameObject(id); // визуал мог пересоздать оболочку
        if (!object)
            return false;
    }

    // Приехал только визуал - положение не трогаем: у живых оно и так идёт по
    // сети, а ForceTransform посреди чужого движения телепортировал бы объект.
    if (!with_transform)
        return true;

    SdkEdit& edit = SdkEditOf(object);
    edit.angles = angles;
    edit.rotated = true;
    edit.scale = scale;
    edit.pinned = pinned;
    SdkApplyTransform(object, edit, position, pinned);

    // Присланное состояние уже применено - обратно хосту его отправлять не надо
    // (да и некому: канал односторонний, но пометка бы осталась висеть).
    SdkNetRemember(id, position, angles, scale, pinned);
    return true;
}


// net91: лампа SDK, пришедшая с хоста. Заводим её у себя под тем же номером и
// тем же набором функций, которым её ставил хост, - поэтому светит она так же.
// Позиция уже разрешённая, «следовать за камерой» на клиенте не включаем: своя
// камера у него в другом месте, и лампа уехала бы за ней.
bool __cdecl xrGameSdkApplyRemoteLight(u32 id, bool present, bool active, bool shadow, int type, float r, float g,
    float b, float brightness, float range, float coneDegrees, const Fvector& position, const Fvector& direction)
{
    const u16 slot = u16(id);

    if (!present)
    {
        SdkLightRemove(int(id));
        const auto it = std::find(s_light_remote.begin(), s_light_remote.end(), slot);
        if (it != s_light_remote.end())
            s_light_remote.erase(it);
        return true;
    }

    if (!SdkLightEnsure(int(id)))
        return false;
    if (std::find(s_light_remote.begin(), s_light_remote.end(), slot) == s_light_remote.end())
        s_light_remote.push_back(slot);

    SdkLightConfigure(int(id), type, r, g, b, brightness, range, coneDegrees, shadow);
    // Включаем до постановки: погашенную лампу движок не переставляет.
    SdkLightActivate(int(id), active);
    SdkLightPlace(int(id), position, direction);
    return true;
}

// Выход с уровня: гасим то, что завели по сети. Рендер уезжает раньше, чем
// выгружается модуль, и переживший его ref_light роняет движок.
void __cdecl xrGameSdkNetLightsReset()
{
    for (const u16 slot : s_light_remote)
        SdkLightRemove(int(slot));
    s_light_remote.clear();
    s_light_sent.clear();
}

void __cdecl xrGameDragEnd()
{
    s_dragging = false;
    SdkNetFlush(true); // net87: отпустили - клиенты должны увидеть это сразу
}

bool __cdecl xrGameObjectPin(u32 id, bool on)
{
    CGameObject* object = SdkGameObject(id);
    if (!object)
        return false;

    SdkEdit& edit = SdkEditOf(object);
    edit.pinned = on;
    if (on)
        edit.position.set(object->Position());
    else if (CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object))
    {
        // Отпустили - возвращаем телу право падать.
        if (CPhysicsShell* shell = holder->PPhysicsShell())
            if (shell->isActive())
                shell->Enable();
    }
    return true;
}

bool __cdecl xrGameObjectPinned(u32 id)
{
    CGameObject* object = SdkGameObject(id);
    if (!object)
        return false;
    const auto it = s_edits.find(object->ID());
    return it != s_edits.end() && it->second.pinned;
}

bool __cdecl xrGameDragging()
{
    return s_dragging;
}

int __cdecl xrGameDragMode()
{
    return s_drag_mode;
}

void __cdecl xrGameSetDragMode(int mode)
{
    if (mode >= 0 && mode <= 2)
        s_drag_mode = mode;
}

bool __cdecl xrGameObjectTransform(u32 id, float* out9)
{
    if (!out9)
        return false;

    CGameObject* object = SdkGameObject(id);
    if (!object)
        return false;

    const Fvector position = object->Position();
    SdkEdit& edit = SdkEditOf(object);
    SdkRefreshAngles(object, edit);

    out9[0] = position.x;      out9[1] = position.y;      out9[2] = position.z;
    out9[3] = rad2deg(edit.angles.x);
    out9[4] = rad2deg(edit.angles.y);
    out9[5] = rad2deg(edit.angles.z);
    out9[6] = edit.scale.x;    out9[7] = edit.scale.y;    out9[8] = edit.scale.z;
    return true;
}

bool __cdecl xrGameObjectSetTransform(u32 id, const float* in9)
{
    if (!in9)
        return false;

    CGameObject* object = SdkGameObject(id);
    if (!object)
        return false;

    SdkEdit& edit = SdkEditOf(object);
    edit.rotated = true;
    edit.angles.set(deg2rad(in9[3]), deg2rad(in9[4]), deg2rad(in9[5]));
    edit.scale.set(in9[6], in9[7], in9[8]);
    clamp(edit.scale.x, 0.05f, 20.f);
    clamp(edit.scale.y, 0.05f, 20.f);
    clamp(edit.scale.z, 0.05f, 20.f);

    SdkApplyTransform(object, edit, Fvector().set(in9[0], in9[1], in9[2]));
    return true;
}

// --- панель редактора -----------------------------------------------------
//
// Состояние light рисует только зарегистрированные и открытые инструменты, а
// меню-бар (ide::ShowMain) работает лишь в full. Пока ни один инструмент не
// открыт, light честно рисует пустоту - это и был "панель не появляется".
// Панель лежит в xrGame, а не в xrSdk: ImGui слинкован сюда (здесь же
// CHudTuner), и отсюда же видно само выделение.

namespace
{
constexpr pcstr SDK_MODE_NAMES[] = { "MOVE", "ROTATE", "SCALE" };

// Указатель ориентации в правом верхнем углу: три оси объекта, повёрнутые
// камерой. Смысл тот же, что у куба вида в редакторах - по нему видно, куда
// смотрит объект и что с ним сейчас делают. Рисуется списком команд ImGui, а
// не геометрией движка: это накладка интерфейса, ей нечего делать в сцене.
void SdkDrawOrientation(const Fmatrix& xform, float radius)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 centre{ origin.x + radius, origin.y + radius };

    ImGui::Dummy({ radius * 2.f, radius * 2.f });

    draw->AddCircleFilled(centre, radius, IM_COL32(20, 20, 24, 140), 48);
    draw->AddCircle(centre, radius, IM_COL32(150, 150, 160, 90), 48);

    struct Axis
    {
        Fvector direction;
        u32 colour;
        pcstr label;
    };
    Axis axes[] = {
        { xform.i, IM_COL32(255, 82, 82, 255), "X" },
        { xform.j, IM_COL32(90, 220, 90, 255), "Y" },
        { xform.k, IM_COL32(90, 150, 255, 255), "Z" },
    };

    // Дальние оси рисуем первыми, иначе ближняя окажется под дальней и
    // указатель начнёт врать именно в тех ракурсах, где он нужнее всего.
    Fvector projected[3];
    int order[3] = { 0, 1, 2 };
    for (int i = 0; i < 3; ++i)
    {
        Fvector normalized = axes[i].direction;
        if (normalized.magnitude() > EPS_S)
            normalized.normalize();
        Device.mView.transform_dir(projected[i], normalized);
    }
    for (int i = 0; i < 2; ++i)
        for (int j = i + 1; j < 3; ++j)
            if (projected[order[i]].z < projected[order[j]].z)
                std::swap(order[i], order[j]);

    const float length = radius - 12.f;
    for (const int index : order)
    {
        const Fvector& v = projected[index];
        const ImVec2 tip{ centre.x + v.x * length, centre.y - v.y * length };

        // Ось, уходящая от зрителя, гасится - так читается глубина. В видовом
        // пространстве этого движка z растёт от камеры, значит z > 0 - "дальше".
        const u32 alpha = u32(v.z > 0.f ? 130 : 255);
        const u32 colour = (axes[index].colour & 0x00FFFFFF) | (alpha << IM_COL32_A_SHIFT);

        draw->AddLine(centre, tip, colour, 2.f);
        draw->AddCircleFilled(tip, 7.f, colour, 16);
        draw->AddText({ tip.x - 4.f, tip.y - 7.f }, IM_COL32(15, 15, 18, 255), axes[index].label);
    }
}
} // namespace

namespace
{
class SdkPanel final : public xray::editor::ide_tool
{
public:
    SdkPanel() { get_open_state() = true; }

    pcstr tool_name() const override { return "SDK"; }

    void on_tool_frame() override
    {
        if (!get_open_state())
            return;

        CGameObject* object = SdkSelectedObject();

        ShowStatus(object);
        if (object)
            ShowOrientation(object);
    }

private:
    void ShowStatus(CGameObject* object)
    {
        ImGui::SetNextWindowPos({ 12.f, 32.f }, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize({ 320.f, 0.f }, ImGuiCond_FirstUseEver);
        if (ImGui::Begin("SDK", &get_open_state(), get_default_window_flags()))
        {
            // Латиница намеренно: атлас шрифта ImGui собирается диапазоном по
            // умолчанию, кириллицы в нём нет.
            ImGui::Text("FPS %3.1f", Device.GetStats().fFPS);

            if (!object)
                ImGui::TextUnformatted("no selection");
            else
                ImGui::Text("id %u  %s", u32(object->ID()), object->cNameSect().c_str());
        }
        ImGui::End();
    }

    // Отдельным окном в правом верхнем углу, а не строкой в панели: во время
    // правки смотрят на объект, а не на список свойств, и цифры должны быть
    // там же, куда и так направлен взгляд.
    void ShowOrientation(CGameObject* object)
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos({ viewport->WorkPos.x + viewport->WorkSize.x - 12.f,
                                  viewport->WorkPos.y + 12.f }, ImGuiCond_Always, { 1.f, 0.f });
        ImGui::SetNextWindowBgAlpha(0.35f);

        constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration
            | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav
            | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_AlwaysAutoResize;

        if (ImGui::Begin("##sdk_orientation", nullptr, flags))
        {
            float transform[9]{};
            const bool known = xrGameObjectTransform(object->ID(), transform);

            SdkDrawOrientation(object->XFORM(), 46.f);

            const int mode = xrGameDragMode();
            ImGui::Text("%s%s", SDK_MODE_NAMES[mode], xrGameDragging() ? "  *" : "");

            if (known)
            {
                ImGui::Separator();
                ImGui::Text("P %7.2f %7.2f %7.2f", transform[0], transform[1], transform[2]);
                ImGui::Text("R %7.1f %7.1f %7.1f", transform[3], transform[4], transform[5]);
                ImGui::Text("S %7.2f %7.2f %7.2f", transform[6], transform[7], transform[8]);
                // Видно сразу: закреплённый объект стоит там, где поставили, и
                // не слушается ни физики, ни ИИ.
                if (xrGameObjectPinned(object->ID()))
                    ImGui::TextUnformatted("PINNED");
            }
        }
        ImGui::End();
    }

};

SdkPanel* s_panel = nullptr;
} // namespace

void __cdecl xrGameSdkPanel(bool on)
{
    if (on == (s_panel != nullptr))
        return;

    if (on)
        s_panel = xr_new<SdkPanel>();
    else
        xr_delete(s_panel);
}

void CCC_RegisterCommands();

extern XRGAMEPLAY_DATA float g_fTimeFactor;

extern "C"
{
XRGAME_API IFactoryObject* __cdecl xrFactory_Create(CLASS_ID clsid)
{
    IFactoryObject* object = object_factory().client_object(clsid);
#ifdef DEBUG
    if (!object)
        return (0);
#endif
    // XXX nitrocaster XRFACTORY: set clsid during factory initialization
    object->GetClassId() = clsid;
    return (object);
}

XRGAME_API void __cdecl xrFactory_Destroy(IFactoryObject* O) { xr_delete(O); }
}

void xrGameModule::initialize(Factory_Create*& pCreate, Factory_Destroy*& pDestroy)
{
    ZoneScoped;

    pCreate = &xrFactory_Create;
    pDestroy = &xrFactory_Destroy;

    g_fTimeFactor = pSettings->r_float("alife", "time_factor"); // XXX: find a better place

    // Fill ui style token
    UIStyles = xr_new<UIStyleManager>();
    // net990 (U7.0): интерфейс игрока (xrUICore: окна + показ RmlUi/QuickJS) - движку, до xray::ui::Initialize
    g_pUserInterface = xray::ui::EngineLink();
    g_pUserInterface->RegisterCommands();
    // register console commands
    CCC_RegisterCommands();
    // register localization
    StringTable().Init();
    // keyboard binding
    CCC_RegisterInput(); // XXX: Move to xrEngine
#ifdef DEBUG
    g_profiler = xr_new<CProfiler>();
#endif

    ImGui::SetAllocatorFunctions(
        [](size_t size, void* /*user_data*/)
        {
            return xr_malloc(size);
        },
        [](void* ptr, void* /*user_data*/)
        {
            xr_free(ptr);
        }
    );
    ImGui::SetCurrentContext(Device.GetImGuiContext());
}

void xrGameModule::finalize()
{
    // net990: модуль игры (и xrUICore) выгружается - движок интерфейс больше не зовёт; объекты RmlUi у рендера -
    // отпустить сейчас (устройство ещё живо, Device.Destroy - позже)
    if (g_pUserInterface)
    {
        g_pUserInterface->OnDeviceDestroy();
        g_pUserInterface = nullptr;
    }
    xr_delete(UIStyles);
    StringTable().Destroy();
    CCC_DeregisterInput(); // XXX: Remove if possible

#ifdef DEBUG
    xr_delete(g_profiler);
#endif
}

IGame_Persistent* xrGameModule::create_persistent()
{
    ZoneScoped;
    object_factory(); // XXX: remove this call
    return xr_new<CGamePersistent>();
}

void xrGameModule::destroy_persistent(IGame_Persistent*& persistent)
{
    xr_delete(persistent);
}
