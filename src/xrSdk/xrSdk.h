#pragma once

// Plain C ABI around the OpenXRay engine, so that a host process (the PyQt SDK)
// can embed it without any C++ ABI or binding-library coupling: ctypes is enough.
//
// Движок живёт в собственном потоке, который создаёт xrsdk_start и гасит
// xrsdk_stop. Хост зовёт всё остальное со своего потока интерфейса - того, что
// владеет hostWindow, - и каждый вызов ждёт конца текущего кадра (ворота, см.
// SdkGate в xrSdk.cpp). Ввод (xrsdk_push_*) ворот не ждёт.
//
//     xrsdk_start(hwnd, "-shoc -i -nosplash");   // поток движка запущен
//     while (!xrsdk_exit_requested())
//         host_tick();                            // своё: камера, захват ввода
//     xrsdk_stop();                               // поток остановлен и собран
//
// The engine keeps process-wide singletons (Core, GEnv, Device, FS), so there is
// exactly one instance per process and no restart after xrsdk_stop().

#ifdef __cplusplus
extern "C" {
#endif

#ifdef XR_PLATFORM_WINDOWS
#   define XRSDK_API __declspec(dllexport)
#else
#   define XRSDK_API __attribute__((visibility("default")))
#endif

// Adopts hostWindow (HWND on Windows, from QWidget::winId()) and starts the
// engine thread. Returns 1 when the thread is off, 0 if already started;
// whether the engine actually came up is xrsdk_start_state().
// Pass "-i" in commandLine so the engine does not grab the mouse globally -
// input is fed in by the host, see xrsdk_push_* in the input bridge.
XRSDK_API int xrsdk_start(void* hostWindow, const char* commandLine);

// Кадры крутит собственный поток движка, запущенный из xrsdk_start; этот вызов
// пустой и оставлен ради хоста, которому по-прежнему есть что делать в своём
// такте. Аппаратное исключение внутри кадра ловится на потоке движка: стек
// уходит в лог, движок помечается мёртвым, xrsdk_alive() отвечает 0.
XRSDK_API void xrsdk_frame(void);

// Старт асинхронный: xrsdk_start возвращает 1, как только поток движка
// запущен, а готовность читается здесь: 0 - не запущен, 1 - стартует,
// 2 - крутит кадры, -1 - упал (стек в логе движка). Пока стартует, все
// xrsdk_* отвечают «нет» и не ждут.
XRSDK_API int xrsdk_start_state(void);

// Телеметрия без ожидания кадра: out4 = fps, x, y, z актёра; level - имя
// уровня. Возвращает 1, если актёр готов (позиция осмысленна). Снимок
// делает поток движка после каждого кадра.
XRSDK_API int xrsdk_snapshot(float* out4, char* level, int size);

// Максимумы с последнего опроса, миллисекунды: out2[0] - сколько поток движка
// ждал ворота перед кадром (то есть хоста), out2[1] - длина самого кадра.
// Возвращает 1, пока поток движка крутит кадры.
XRSDK_API int xrsdk_frame_stats(float* out2);

// Hang diagnostics. xrsdk_frame_running_ms: how long the engine frame that is
// in progress right now has been running (0 between frames). Both calls skip
// the gate on purpose - they exist for the case where the frame never ends.
XRSDK_API int xrsdk_frame_running_ms(void);
// Writes the engine thread's current stack into the engine log (suspends it
// for the context capture only). Returns the number of frames logged.
XRSDK_API int xrsdk_dump_engine_stack(const char* reason);

// Frame profile: the engine's per-frame statistics (the same lines the rs_stats
// overlay draws) as text, without the overlay. Enable first; the timers only
// gather while enabled. xrsdk_frame_profile copies the last frame's lines,
// '\n'-separated, and returns the frame number they belong to (0 = nothing yet).
XRSDK_API void xrsdk_profile_enable(int on);
XRSDK_API unsigned xrsdk_frame_profile(char* out, int size);

// 0 once the engine has faulted or been stopped. After a fault the only way
// forward is a new process - the engine's singletons cannot be rebuilt.
XRSDK_API int xrsdk_alive(void);

// Non-zero once the engine wants to quit (console 'quit', SDL_QUIT).
XRSDK_API int xrsdk_exit_requested(void);

// Tears the engine down. Not restartable within the same process.
XRSDK_API void xrsdk_stop(void);

// Queues an engine console command, e.g. "jump_to_level escape".
// Returns 1 if it was handed to the console, 0 if the engine is not up yet.
XRSDK_API int xrsdk_console(const char* command);

// Runs a Lua chunk in the game's script engine (via the 'run_string' console
// command, so it needs a level to be loaded). Same return contract.
XRSDK_API int xrsdk_lua(const char* chunk);

// --- input bridge ---------------------------------------------------------
//
// The engine reads input exclusively from SDL's event queue (xr_input.cpp uses
// SDL_PeepEvents over the SDL_MOUSEMOTION..SDL_MOUSEWHEEL and
// SDL_KEYDOWN..SDL_KEYMAPCHANGED ranges), so a host can simply post events into
// that queue instead of letting SDL subclass the window's WndProc and fight Qt
// over it. Coordinates are in viewport pixels; `scancode` is an SDL_Scancode.

XRSDK_API void xrsdk_push_key(int scancode, int down);
XRSDK_API void xrsdk_push_text(const char* utf8);
XRSDK_API void xrsdk_push_mouse_motion(int x, int y, int dx, int dy);
XRSDK_API void xrsdk_push_mouse_button(int button, int down, int x, int y); // 1=left 2=middle 3=right
XRSDK_API void xrsdk_push_mouse_wheel(int dx, int dy);

// Pointer events that did not come through these calls are dropped before the
// engine sees them - otherwise the real pointer passing over the adopted window
// would turn the camera on its own. Keyboard is untouched.

// Tell the engine its drawable changed size (Qt resizeEvent).
XRSDK_API void xrsdk_resize(int width, int height);

// Non-zero while the game draws its own cursor (dialogs, inventory, PDA).
// A host holding the system pointer captured must release it while this is
// set: the in-game cursor follows the real pointer, so keeping it warped to
// the viewport centre pins the in-game cursor to the centre as well.
XRSDK_API int xrsdk_ui_cursor_visible(void);

// --- actor ----------------------------------------------------------------
//
// xrsdk_actor_ready() is the gate: it goes non-zero once the level has finished
// loading and the actor exists. Everything else here returns 0 until then, so a
// host that wants to drop the player somewhere specific polls it after starting
// the game rather than guessing at a delay.

XRSDK_API int xrsdk_actor_ready(void);
XRSDK_API int xrsdk_actor_get_position(float* out3);
XRSDK_API int xrsdk_actor_set_position(float x, float y, float z);
XRSDK_API int xrsdk_actor_get_direction(float* outHeading); // radians
XRSDK_API int xrsdk_actor_set_direction(float heading); // radians

// Проиграть анимацию покоя активного оружия прямо сейчас. Это тот же ролик,
// который игра сама заводит после двадцати секунд без движения, и у каждого
// ствола он свой. Возвращает 0, если оружия нет или оно занято.
XRSDK_API int xrsdk_actor_inspect(void);

// Fun Mod: здоровье остаётся живым и тратится, а выносливость, ограничение
// веса, задержка прыжка и запрет спринта в костюме - нет. Отдельно от God Mode
// и не заменяет его.
XRSDK_API void xrsdk_fun_mode(int on);
XRSDK_API int xrsdk_fun_mode_get(void);

// Держит ли сейчас правку на ходу (CapsLock). Только чтобы показать это в
// интерфейсе: сам режим живёт в движке и хосту не подчиняется.
XRSDK_API int xrsdk_grabbing(void);

// Подсветить объект зелёной рамкой - для наведения в списке. Это не выбор:
// выбранный остаётся выбранным. -1 снимает подсветку.
XRSDK_API void xrsdk_highlight(int id);

// Одолжить персонажа: пока это включено, он не думает сам - не выбирает врага,
// не строит маршрут - и делает то, что ему велят, даже будучи враждебным.
// Выключили - вернулся к своим делам вместе со своим отношением к игроку.
XRSDK_API void xrsdk_npc_hold(int id, int on);

// Swaps the actor's visual, e.g. "actors\\stalker_neytral\\stalker_neytral_1".
XRSDK_API int xrsdk_actor_set_visual(const char* visual);

// Level names from the game graph, one per line - exactly what the
// jump_to_level console command accepts. Buffer contract as above.
XRSDK_API int xrsdk_level_list(char* buffer, int size);

// Third person: shows the actor's model and puts away the first-person weapon.
// A camera flying away from him wants both, and in the engine it is one switch.
XRSDK_API int xrsdk_actor_third_person(int on);

// Health and its ceiling; pass 0 to leave either alone.
XRSDK_API int xrsdk_actor_get_health(float* current, float* maximum);
XRSDK_API int xrsdk_actor_set_health(float current, float maximum);

// Hides every HUD and UI layer, including the game-over text.
XRSDK_API void xrsdk_hud_enable(int on);
XRSDK_API int xrsdk_hud_enabled(void);

// Dynamic lights the host owns: a torch riding the active camera and as many
// placed lights as a rig needs. Ids are stable - a freed id leaves a hole.
// type: 1 = point, 2 = spot. Angles in degrees, positions in world space.
XRSDK_API int xrsdk_light_add(void); // -1 if the renderer refused
XRSDK_API int xrsdk_light_remove(int id);
XRSDK_API void xrsdk_light_clear(void);
XRSDK_API int xrsdk_light_count(void); // upper bound on ids, holes included
XRSDK_API int xrsdk_light_exists(int id);
XRSDK_API int xrsdk_light_configure(int id, int type, float r, float g, float b,
    float brightness, float range, float cone_degrees, int shadow);
XRSDK_API int xrsdk_light_place(int id, float x, float y, float z, float dx, float dy, float dz);
XRSDK_API int xrsdk_light_follow_camera(int id, int follow);
XRSDK_API int xrsdk_light_activate(int id, int on);
XRSDK_API int xrsdk_light_is_active(int id);
XRSDK_API int xrsdk_light_get(int id, float* out6); // position xyz + direction xyz

// --- staging ---------------------------------------------------------------
//
// A way into the engine's own scripted-scene system. Take the NPC away from its
// AI with xrsdk_npc_script, then queue steps: each is an animation, a walk to a
// point, a look direction, or any combination. -1 / 0 means refused - an
// unknown section or an animation the model does not carry, both of which are
// fatal if handed to the engine unchecked.
XRSDK_API int xrsdk_npc_spawn(const char* section, float x, float y, float z); // -1 on refusal
XRSDK_API int xrsdk_npc_alive(int id);
XRSDK_API int xrsdk_npc_position(int id, float* out3);
XRSDK_API int xrsdk_npc_script(int id, int on);
XRSDK_API int xrsdk_npc_has_animation(int id, const char* animation);
XRSDK_API int xrsdk_npc_action(int id, const char* animation, const float* move_to,
    const float* look_at); // move_to / look_at: float[3] or null
XRSDK_API int xrsdk_npc_clear(int id);

/* What the object is doing right now, one "key: value" per line. Pass a null
   buffer to ask for the size, as with every other dump here. */
XRSDK_API int xrsdk_npc_info(int id, char* buffer, int size);

/* Every animation cycle this object's visual carries, one per line. */
XRSDK_API int xrsdk_npc_animations(int id, char* buffer, int size);

/* Everyone alive within radius of the actor: id \t section \t name \t kind. */
XRSDK_API int xrsdk_npc_nearby(float radius, char* buffer, int size);

/* Faction relations. The list is one community name per line; the getter and
   setter work on the community-to-community table, which is live for as long as
   the process runs - game_relations.ltx is what the next start reads. */
/* --- editor ---------------------------------------------------------- */

/* 1, если движок поднят с ключом -sdk. */
XRSDK_API int xrsdk_sdk_mode(void);

/* Состояние встроенной ImGui-панели: 0 hidden, 1 full, 2 light; -1 если движка
   нет. Клавиша F10 в хосте ненадёжна - она идёт через мост ввода, - поэтому
   переключать её лучше отсюда. */
XRSDK_API int xrsdk_ide_state(void);
XRSDK_API int xrsdk_ide_set_state(int state);

/* Пикинг лучом. nx/ny нормированы 0..1 от левого верхнего угла вьюпорта.
   Возвращает 1, если луч во что-то попал; out_id получает -1, когда это была
   статическая геометрия уровня, а не объект. */
XRSDK_API int xrsdk_pick(float nx, float ny, int* out_id, float* out_pos3);

/* Подсветка выбранного. -1 снимает выделение. */
XRSDK_API int xrsdk_select(int id);
XRSDK_API int xrsdk_selected(void);

// Правка трансформа выбранного объекта одним жестом.
// mode: 0 перемещение, 1 поворот, 2 масштаб.
// axis для перемещения: 0 горизонталь (X/Z), 1 высота;
//      для поворота: 0 рыскание, 1 тангаж, 2 крен;
//      для масштаба: 0 равномерный, 1/2/3 по X/Y/Z.
// out9/in9: позиция(3), углы в градусах(3), масштаб(3).
XRSDK_API int xrsdk_drag_begin(float nx, float ny, int mode, int axis);
XRSDK_API int xrsdk_drag_to(float nx, float ny, float* out9);
XRSDK_API void xrsdk_drag_end(void);
XRSDK_API void xrsdk_drag_mode(int mode);
XRSDK_API int xrsdk_object_transform(int id, float* out9);
XRSDK_API int xrsdk_object_set_transform(int id, const float* in9);

// --- постановка -----------------------------------------------------------
// Инвентарь владельца: id \t секция \t имя \t в руках. Буферный договор общий.
XRSDK_API int xrsdk_npc_inventory(int id, char* buffer, int size);
XRSDK_API int xrsdk_npc_set_health(int id, float health); // 0..1
XRSDK_API int xrsdk_npc_get_health(int id, float* out);
XRSDK_API int xrsdk_npc_set_visual(int id, const char* visual);
XRSDK_API int xrsdk_npc_give_item(int id, const char* section);
XRSDK_API int xrsdk_npc_drop_item(int item_id);
XRSDK_API int xrsdk_npc_active_item(int id, int item_id);

// Доиграть и застыть: отбирает логику и останавливает анимационные бленды.
XRSDK_API int xrsdk_npc_freeze(int id, int on);
XRSDK_API int xrsdk_npc_frozen(int id);

// Реплика: путь звука так, как его знает gamedata\sounds, без расширения.
XRSDK_API int xrsdk_npc_say(int id, const char* sound);
XRSDK_API int xrsdk_npc_say_stop(int id);

// Закрепление объекта на месте. Правка трансформа включает его сама.
XRSDK_API int xrsdk_object_pin(int id, int on);
XRSDK_API int xrsdk_object_pinned(int id);

XRSDK_API int xrsdk_community_list(char* buffer, int size);
XRSDK_API int xrsdk_community_relation_get(const char* from, const char* to, int* out);
XRSDK_API int xrsdk_community_relation_set(const char* from, const char* to, int value);

// Where the rendering camera actually is, whoever owns it. Unlike
// xrsdk_camera_get this answers without the SDK camera being attached, which is
// what anything placed "at the camera" needs.
XRSDK_API int xrsdk_view_get(float* out6); // position xyz + direction xyz

// The actor's inventory, one item per line: id \t section \t name.
XRSDK_API int xrsdk_actor_inventory(char* buffer, int size);

// Frames per second as the engine counts them.
XRSDK_API float xrsdk_fps(void);

// --- world ----------------------------------------------------------------
//
// Pause freezes simulation and the game clock; the host keeps calling
// xrsdk_frame() and keeps getting a live, rendered, frozen frame.

XRSDK_API void xrsdk_pause(int on);
XRSDK_API int xrsdk_paused(void);

// Weather cycle names as loaded from this resource set, one per line. Same
// buffer contract as xrsdk_settings_dump: pass null to ask for the size.
XRSDK_API int xrsdk_weather_list(char* buffer, int size);
XRSDK_API const char* xrsdk_weather_current(void);
XRSDK_API int xrsdk_weather_set(const char* name, int forced); // 0 if unknown
XRSDK_API float xrsdk_rain_factor(void);
// Live fine-weather control (24 floats: 0-2 fog rgb,3 density,4 far,5-7 sky rgb,
// 8 sky rot,9-11 sun rgb,12-14 sun dir,15 wind vel,16 wind dir,17-19 ambient,
// 20-22 hemi rgb,23 rain). env_get reads live values; env_set stores override;
// env_override toggles applying them (snapshots current on enable).
XRSDK_API int xrsdk_env_get(float* out, int count);
XRSDK_API int xrsdk_env_set(const float* in, int count);
XRSDK_API int xrsdk_env_override(int on);
XRSDK_API int xrsdk_env_override_get(void);
// net640: world state (20 floats): 0 valid, 1 T C, 2 RH %, 3 dew point C, 4 daylight, 5 rain, 6 fog,
// 7 wind m/s, 8 wind mean, 9 wind heading deg, 10 gust, 11 T at camera, 12 RH at camera, 13 pressure kPa,
// 14 outdoor at camera, 15 surfaces valid (DG), 16 wet, 17 puddles, 18 dew, 19 frost.
XRSDK_API int xrsdk_world_get(float* out, int count);

// Game clock. xrsdk_time_add only moves forward - the alife schedule cannot be
// rewound - so "fast forward to 06:00" is an addition the host computes.
XRSDK_API int xrsdk_time_get(unsigned* days, unsigned* hours, unsigned* mins);
XRSDK_API int xrsdk_time_add(unsigned days, unsigned hours, unsigned mins);
// net564: world calendar - any date, back or forward (the alife clock still only moves
// forward: within 24 h for the time of day; the day difference goes to env_date_offset).
XRSDK_API int xrsdk_date_get(unsigned* year, unsigned* month, unsigned* day, unsigned* hours, unsigned* mins);
XRSDK_API int xrsdk_date_set(unsigned year, unsigned month, unsigned day, unsigned hours, unsigned mins);

// Name of the loaded level, "" when none. Valid until the next call.
XRSDK_API const char* xrsdk_level_name(void);

// Console variables as tab-separated lines - see SdkDumpSettings in
// xrEngine/SdkCamera.h for the format. Returns the size the dump needs;
// call with a null buffer to size it first.
XRSDK_API int xrsdk_settings_dump(char* buffer, int size);

// net454: all console commands, actions included (autocomplete), as
// "name \t kind \t value \t info" lines - see SdkConsoleList. Same contract.
XRSDK_API int xrsdk_console_list(char* buffer, int size);

// --- camera & capture -----------------------------------------------------
//
// An externally driven camera effector (xrEngine/SdkCamera.h). Attach takes the
// camera over without jumping - it seeds itself from the current view. Angles
// are heading/pitch/bank in radians, fov in degrees; pass fov <= 0 to keep the
// current one. All of these need a loaded level and return 0 otherwise.

XRSDK_API int xrsdk_camera_attach(void);
XRSDK_API void xrsdk_camera_detach(void);
XRSDK_API int xrsdk_camera_attached(void);
XRSDK_API int xrsdk_camera_set(float x, float y, float z, float h, float p, float b, float fov);
XRSDK_API int xrsdk_camera_get(float* out7); // x y z h p b fov

// mode 0 (SM_NORMAL) writes a numbered jpeg into $screenshots$ and ignores name.
XRSDK_API void xrsdk_screenshot(int mode, const char* name);

#ifdef __cplusplus
} // extern "C"
#endif
