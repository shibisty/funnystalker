#pragma once

#include "Core/xrCore/clsid.h"
#include "Engine/xrEngine/EngineAPI.h"

#ifdef XRAY_STATIC_BUILD
#    define XRGAME_API
#else
#    ifdef XRGAME_EXPORTS
#        define XRGAME_API XR_EXPORT
#    else
#        define XRGAME_API XR_IMPORT
#    endif
#endif

extern "C"
{
XRGAME_API IFactoryObject* __cdecl xrFactory_Create(CLASS_ID clsid);
XRGAME_API void __cdecl xrFactory_Destroy(IFactoryObject* O);

// True while the game draws its own cursor - dialogs, inventory, PDA, menus.
// An embedding host needs this: CUICursor::UpdateCursorPosition() takes the
// cursor's absolute position from SDL_GetMouseState() unless input is
// exclusive, so a host that keeps the system pointer warped to the viewport
// centre pins the in-game cursor there too. Hand the pointer back while this
// is true. Lives here because CUICursor belongs to xrUICore, which xrEngine
// cannot reach.
XRGAME_API bool __cdecl xrGameUICursorVisible();

// Actor access for the SDK host. Everything here needs a level that has
// finished loading AND a spawned actor - xrGameActorReady() is the gate, and
// the others return false until it is true. Same reason these live in xrGame:
// CActor is not visible from xrEngine.
XRGAME_API bool __cdecl xrGameActorReady();
XRGAME_API bool __cdecl xrGameActorGetPosition(float* out3);
XRGAME_API bool __cdecl xrGameActorSetPosition(float x, float y, float z);
XRGAME_API bool __cdecl xrGameActorGetDirection(float* outHeading);
// The actor's inventory, one item per line: id \t section \t name.
// Same buffer contract as the other dumps: pass null to ask for the size.
XRGAME_API u32 __cdecl xrGameActorInventory(pstr buffer, u32 size);

XRGAME_API bool __cdecl xrGameActorSetVisual(pcstr visual);

// Third person shows the actor's model and puts away the first-person weapon -
// see the note at the implementation, it is one switch for both.
XRGAME_API bool __cdecl xrGameActorThirdPerson(bool on);

// Health and its ceiling. Pass 0 to leave either alone.
XRGAME_API bool __cdecl xrGameActorGetHealth(float* outCurrent, float* outMax);
XRGAME_API bool __cdecl xrGameActorSetHealth(float current, float maximum);
// Проиграть анимацию покоя активного оружия прямо сейчас - ту, которую игра
// заводит сама после двадцати секунд без движения. У каждого ствола своя.
XRGAME_API bool __cdecl xrGameActorInspect();

XRGAME_API bool __cdecl xrGameActorSetDirection(float heading);

// --- staging --------------------------------------------------------------
// A way into the engine's own scripted-scene system from outside Lua. The id is
// the engine object id; u32(-1) means the spawn was refused.
XRGAME_API u32 __cdecl xrGameSpawnNpc(pcstr section, float x, float y, float z);
XRGAME_API bool __cdecl xrGameNpcAlive(u32 id);
XRGAME_API bool __cdecl xrGameNpcGetPosition(u32 id, float* out3);

// Takes the object away from its AI (and gives it back).
XRGAME_API bool __cdecl xrGameNpcScriptControl(u32 id, bool on);

// True if the object's visual actually carries that motion. Ask before playing:
// a missing cycle is fatal inside the renderer, not recoverable.
XRGAME_API bool __cdecl xrGameNpcHasAnimation(u32 id, pcstr animation);

// Queues one step. Any of the three may be null: animation in place, walk
// without an animation, look without moving. moveTo/lookAt are float[3].
XRGAME_API bool __cdecl xrGameNpcAction(u32 id, pcstr animation, const float* moveTo,
    const float* lookAt);
XRGAME_API bool __cdecl xrGameNpcClearActions(u32 id);

// What the object is doing right now, one "key: value" per line: kind, health,
// whether a Lua binder is still issuing orders, who holds script control, how
// much is queued. Same buffer contract as the other dumps: pass null for size.
XRGAME_API u32 __cdecl xrGameNpcInfo(u32 id, pstr buffer, u32 size);

// Every cycle this object's visual carries, one per line. Read off the skeleton,
// because the set belongs to the model, not to the class.
XRGAME_API u32 __cdecl xrGameNpcAnimations(u32 id, pstr buffer, u32 size);

// Everyone alive within radius of the actor: id \t section \t name \t kind.
// Pass radius <= 0 for the whole level.
XRGAME_API u32 __cdecl xrGameNpcNearby(float radius, pstr buffer, u32 size);

// --- постановка -----------------------------------------------------------
// Инвентарь любого владельца - NPC или актёра: id \t секция \t имя \t в руках.
// Тот же буферный договор, что и у прочих дампов: null, чтобы спросить размер.
XRGAME_API u32 __cdecl xrGameNpcInventory(u32 id, pstr buffer, u32 size);

XRGAME_API bool __cdecl xrGameNpcSetHealth(u32 id, float health); // 0..1
XRGAME_API bool __cdecl xrGameNpcGetHealth(u32 id, float* out);
XRGAME_API bool __cdecl xrGameNpcSetVisual(u32 id, pcstr visual);
XRGAME_API bool __cdecl xrGameNpcGiveItem(u32 id, pcstr section);
XRGAME_API bool __cdecl xrGameNpcDropItem(u32 itemId);  // убирает из кадра совсем
XRGAME_API bool __cdecl xrGameNpcActiveItem(u32 id, u32 itemId); // взять в руки

// Реплика от объекта: путь к звуку так, как его знает gamedata\sounds, без
// расширения. Звучит от объекта, с его затуханием - это штатный путь xr_sound.
// Доиграть и застыть. Отбирает у объекта логику и обнуляет скорость его
// анимационных блендов - скелет остаётся в том кадре, до которого доиграл.
XRGAME_API bool __cdecl xrGameNpcFreeze(u32 id, bool on);
// net1177: убрать объект сцены с уровня (DestroyObject - уходит следующим кадром). Для xrFrame --serve: подставка
// предыдущего кадра не должна оставаться в следующем.
XRGAME_API bool __cdecl xrGameNpcRemove(u32 id);
XRGAME_API bool __cdecl xrGameNpcFrozen(u32 id);

XRGAME_API bool __cdecl xrGameNpcSay(u32 id, pcstr sound);
XRGAME_API bool __cdecl xrGameNpcSayStop(u32 id);

// Level names from the game graph, one per line - what jump_to_level accepts.
// Same buffer contract as the other dumps: pass null to ask for the size.
XRGAME_API u32 __cdecl xrGameLevelList(pstr buffer, u32 size);

// Game clock. Reading needs a running level; adding also needs alife, and only
// ever moves forward - see the note at the implementation.
XRGAME_API bool __cdecl xrGameTimeGet(u32* days, u32* hours, u32* mins);
XRGAME_API bool __cdecl xrGameTimeAdd(u32 days, u32 hours, u32 mins);
// net564: world calendar. Date = game clock date + env_date_offset days; set moves the
// clock forward to the time of day (< 24 h) and puts the day difference, either way, into the offset.
XRGAME_API bool __cdecl xrGameDateGet(u32* year, u32* month, u32* day, u32* hours, u32* mins);
XRGAME_API bool __cdecl xrGameDateSet(u32 year, u32 month, u32 day, u32 hours, u32 mins);

// --- relations ------------------------------------------------------------
// The community-to-community table: one term of every NPC's attitude, and the
// only one that applies to a whole faction at once. Live changes last as long
// as the process - the table is a static loaded from game_relations.ltx.
// --- selection ------------------------------------------------------------
// Пикинг лучом из точки вьюпорта. nx/ny нормированы 0..1 от левого верхнего
// угла. outId получает u32(-1), если луч попал в статическую геометрию: место
// в мире при этом всё равно известно и лежит в outPos3.
XRGAME_API bool __cdecl xrGamePick(float nx, float ny, u32* outId, float* outPos3);

// Подсветка. u32(-1) снимает выделение.
XRGAME_API bool __cdecl xrGameSelect(u32 id);
XRGAME_API u32 __cdecl xrGameSelected();

// Зовётся из CLevel::OnRender, наружу не выставляется через xrSdk.
// Держим ли мы этот объект силой. Спрашивают CAI_Stalker и CCustomMonster в
// начале обновления: пока держим, их собственные решения только спорят с нашими.
XRGAME_API bool __cdecl xrGameSdkHeld(u16 id);
XRGAME_API void __cdecl xrGameSdkHold(u32 id, bool on);

// Подсветка под курсором в списке - отдельно от выбора. u32(-1) снимает её.
XRGAME_API void __cdecl xrGameHighlight(u32 id);

XRGAME_API void __cdecl xrGameSelectionRender();

// Окно "SDK" в панели редактора: создать/снести. Живёт здесь, а не в xrSdk,
// потому что ImGui слинкован в xrGame.
XRGAME_API void __cdecl xrGameSdkPanel(bool on);
// Отпустить то, что SDK держит сам (реплики), пока движок ещё жив.
XRGAME_API void __cdecl xrGameSdkShutdown();

// Перетаскивание выбранного объекта. axis: 0 - по горизонтали (X/Z), 1 - по
// высоте (Y). Begin запоминает точку захвата, поэтому объект не прыгает
// центром под курсор. Begin возвращает false, если тащить нечего или луч
// скользит вдоль плоскости - тогда To вызывать не нужно.
// mode: 0 перемещение, 1 поворот, 2 масштаб.
// axis для перемещения: 0 - горизонталь (X/Z), 1 - высота.
// axis для поворота: 0 - рыскание, 1 - тангаж, 2 - крен.
// axis для масштаба: 0 - равномерный, 1/2/3 - по X/Y/Z.
// out9: позиция(3), углы в градусах(3), масштаб(3).
XRGAME_API bool __cdecl xrGameDragBegin(float nx, float ny, int mode, int axis);
XRGAME_API bool __cdecl xrGameDragTo(float nx, float ny, float* out9);
XRGAME_API void __cdecl xrGameDragEnd();
XRGAME_API bool __cdecl xrGameDragging();

// Режим держится в движке, а не только в хосте: указатель в углу показывает
// его сам, и лишний канал из Qt ради одного целого числа не нужен.
// Правка на ходу: пока держится CapsLock, мышь принадлежит объекту под
// прицелом, а не камере. Эти четыре зовутся из CActor::IR_On* и отвечают true,
// если событие забрали себе.
XRGAME_API bool __cdecl xrGameSdkGrabMouse(int dx, int dy);
XRGAME_API bool __cdecl xrGameSdkGrabWheel(float y);
XRGAME_API bool __cdecl xrGameSdkGrabCommand(int cmd, bool press);
XRGAME_API bool __cdecl xrGameSdkGrabbing();

// Fun Mod: здоровье живое и тратится, а всё, что мешает съёмке - нет.
// Выносливости не убывает, спринт включён сам и работает в любом костюме,
// прыжок без задержки, переносимый вес не ограничен.
XRGAME_API bool __cdecl xrGameFunMode();
XRGAME_API void __cdecl xrGameSetFunMode(bool on);

XRGAME_API int __cdecl xrGameDragMode();
XRGAME_API void __cdecl xrGameSetDragMode(int mode);

// Тот же out9 для произвольного объекта - числовые поля и сброс.
XRGAME_API bool __cdecl xrGameObjectTransform(u32 id, float* out9);
XRGAME_API bool __cdecl xrGameObjectSetTransform(u32 id, const float* in9);

// Закрепление: пока включено, объект каждый кадр возвращается на записанное
// место, а его физическое тело усыпляется. Без этого поставленное не стоит -
// физика тянет ящик на пол, ИИ уводит сталкера, UpdateCL переписывает XFORM.
// Любая правка трансформа включает закрепление сама; xrGameNpcAction с
// маршрутом - выключает.
XRGAME_API bool __cdecl xrGameObjectPin(u32 id, bool on);
XRGAME_API bool __cdecl xrGameObjectPinned(u32 id);

// Из CLevel::OnFrame: заново накладывает масштаб, который движок не хранит.
XRGAME_API void __cdecl xrGameSdkFrame();

// net87: правка SDK, пришедшая с хоста по сети. Клиент применяет её тем же
// кодом, которым хост применяет свою (SdkApplyTransform), поэтому объект
// встаёт ровно так же. Возвращает false, если объекта с таким id здесь нет.
XRGAME_API bool __cdecl xrGameSdkApplyRemoteEdit(u32 id, const Fvector& position, const Fvector& angles,
    const Fvector& scale, bool pinned, bool with_transform, pcstr visual);

// net91: лампа SDK, пришедшая с хоста. Свет, поставленный в SDK, это рендерный
// источник в процессе хоста, а не сущность мира, поэтому сам по себе он до
// клиента не доезжал. present=false означает «лампу убрали».
XRGAME_API bool __cdecl xrGameSdkApplyRemoteLight(u32 id, bool present, bool active, bool shadow, int type,
    float r, float g, float b, float brightness, float range, float coneDegrees, const Fvector& position,
    const Fvector& direction);

// Гасит лампы, заведённые по сети. Зовётся из CLevel::net_Stop: ref_light не
// должен пережить рендер.
XRGAME_API void __cdecl xrGameSdkNetLightsReset();

XRGAME_API u32 __cdecl xrGameCommunityList(pstr buffer, u32 size);
XRGAME_API bool __cdecl xrGameCommunityRelationGet(pcstr from, pcstr to, int* out);
XRGAME_API bool __cdecl xrGameCommunityRelationSet(pcstr from, pcstr to, int value);
}

class xrGameModule final : public GameModule
{
public:
    void initialize(Factory_Create*& pCreate, Factory_Destroy*& pDestroy) override;
    void finalize() override;
    IGame_Persistent* create_persistent() override;
    void destroy_persistent(IGame_Persistent*& persistent) override;
};

extern XRGAME_API xrGameModule xrGame;
