#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net1212 (G3.1c-6): домен уровня за швом. CLevel (механизм: сеть, объекты, физика, кадр) не включает доменные
// заголовки (актёр, карта, задания, торговля, меню, обучение, mp-проекции) - он зовёт эти функции, а их тело
// (level_game.cpp, DOMAIN в game_layers.py) знает доменные типы. Это корень композиции домена уровня.
// типы ядра (u16, Fvector, pcstr) - из pch

class CMapManager;
class CGameTaskManager;
class CCustomHUD;
class CZoneList;
class CUIGameCustom; // net1246
class CGameObject;
class CInventoryOwner;
class IGameObject;
class IInputReceiver;
class NET_Packet;
namespace collide { struct rq_result; }

namespace level_game
{
void create_managers(CMapManager*& map, CGameTaskManager*& tasks); // карта и задания (не на выделенном сервере)
void destroy_managers(CMapManager*& map, CGameTaskManager*& tasks);
CCustomHUD* create_hud();
void render_ui(); // интерфейс HUD (CHUDManager::RenderUI)
void reset_storage(CMapManager* map, CGameTaskManager* tasks); // A-Life (вы)гружен - хранилища меток и заданий заново
void update_map(CMapManager* map, bool parallel); // parallel - в Device.seqParallel (mtMap)
void update_tasks(CGameTaskManager* tasks);

void on_destroy_begin(); // mp: апгрейды клиента, звуки сервера - до сноса Lua/звука
void on_destroy_end(IInputReceiver* level); // торговые параметры, обучение (ввод уровня)

bool on_world_sound(u16 dest, NET_Packet& packet); // GE_WORLD_SOUND у клиента
void client_update(); // кадр клиента (звуки сервера за марионеткой)
void server_player_update(); // кадр сервера: ПДА игроков, db.actor
bool move_actor(IGameObject* object, const Fvector& pos, const Fvector& dir); // M_MOVE_PLAYERS; false - не актёр
void debug_render_object(IGameObject* object); // физобъекты, рестрикторы, лестницы, базы команд
void session_terminate(pcstr reason); // меню
void sdk_frame(); // кадр хоста SDK (xrGameSdkFrame)
bool talk_sound_playing(const CInventoryOwner* partner); // net1220: окно разговора с ним открыто, реплика звучит
bool sdk_held(u16 id); // net1218: персонаж у SDK (правка на ходу) - ИИ не думает
void debug_map_location(u16 id, pcstr hint); // net1218: отладочная метка НПС на карте (_DEBUG)
void sdk_selection_render(); // подсветка выбранного объекта редактора
// net1215: сеть уровня (Level_network.cpp) - меню ошибок подключения и UI при остановке
enum class menu_error { different_version, invalid_password, invalid_host, session_full };
void menu_set_error(menu_error e, bool only_if_none = false);
void on_net_stop_ui(); // лампы SDK по сети, диалоги, ПДА, обучение
// net1216: мелкие обращения механизмов к домену
void hide_top_dialog(); // Esc: закрыть верхний диалог
void menu_screenshot_for_save(pcstr path); // скриншот сейва (меню)
bool sdk_apply_remote_edit(u32 id, const Fvector& position, const Fvector& angles, const Fvector& scale, bool del,
    bool hide, pcstr visual); // net87
bool sdk_apply_remote_light(u32 id, bool present, bool active, bool shadow, int type, float r, float g, float b,
    float brightness, float range, float cone, const Fvector& position, const Fvector& direction); // net91
bool move_artefact(IGameObject* object, const Fvector& pos); // M_COMPRESSED_UPDATE_OBJECTS; false - не артефакт
void set_effector_dof(const Fvector& dof); // эффектор DOF (CGamePersistent)
void restore_effector_dof();
bool debug_render_team_base(IGameObject* object); // net1224: база команды (MP) - отладочный рендер; false - не база
shared_str time_string(u64 time, int precision); // net1224: InventoryUtilities (ETimePrecision)
shared_str date_string(u64 time, int precision); // EDatePrecision
shared_str game_time_string_minutes(); // игровое время до минут
shared_str uptime_string(u32 ms); // время работы сервера до секунд с днями
bool hud_tuner_active(); // настройка худа (CGamePersistent::GetHudTuner)
collide::rq_result& hud_ray_query(); // луч прицела худа (CHUDManager)
CZoneList* create_hud_zones(); // зоны для детекторов худа
void destroy_hud_zones(CZoneList*& list);

// net1243 (G1b.5): механизм (CLevel и др.) зовёт функции выше, тела - в домене. Для DLL xrGameplay связь не через
// линковку, а через таблицу: экземпляр - objects/base/domain_hooks.cpp (механизм), заполняет level_game.cpp (домен) при
// загрузке модуля; объявления выше - справочник, вызовы идут через inline-обёртки ниже.
struct hooks_t // net1243 (G1b.5): тела - домен (level_game.cpp) регистрирует при загрузке модуля
{
    void (*create_managers)(CMapManager*& map, CGameTaskManager*& tasks){};
    void (*destroy_managers)(CMapManager*& map, CGameTaskManager*& tasks){};
    CCustomHUD* (*create_hud)(){};
    void (*render_ui)(){};
    void (*reset_storage)(CMapManager* map, CGameTaskManager* tasks){};
    void (*update_map)(CMapManager* map, bool parallel){};
    void (*update_tasks)(CGameTaskManager* tasks){};
    void (*on_destroy_begin)(){};
    void (*on_destroy_end)(IInputReceiver* level){};
    bool (*on_world_sound)(u16 dest, NET_Packet& packet){};
    void (*client_update)(){};
    void (*server_player_update)(){};
    bool (*move_actor)(IGameObject* object, const Fvector& pos, const Fvector& dir){};
    void (*debug_render_object)(IGameObject* object){};
    void (*session_terminate)(pcstr reason){};
    void (*sdk_frame)(){};
    bool (*talk_sound_playing)(const CInventoryOwner* partner){};
    bool (*sdk_held)(u16 id){};
    void (*debug_map_location)(u16 id, pcstr hint){};
    void (*sdk_selection_render)(){};
    void (*menu_set_error)(menu_error e, bool only_if_none){};
    void (*on_net_stop_ui)(){};
    void (*hide_top_dialog)(){};
    void (*menu_screenshot_for_save)(pcstr path){};
    bool (*sdk_apply_remote_edit)(u32 id, const Fvector& position, const Fvector& angles, const Fvector& scale, bool del, bool hide, pcstr visual){};
    bool (*sdk_apply_remote_light)(u32 id, bool present, bool active, bool shadow, int type, float r, float g, float b, float brightness, float range, float cone, const Fvector& position, const Fvector& direction){};
    bool (*move_artefact)(IGameObject* object, const Fvector& pos){};
    void (*set_effector_dof)(const Fvector& dof){};
    void (*restore_effector_dof)(){};
    bool (*debug_render_team_base)(IGameObject* object){};
    shared_str (*time_string)(u64 time, int precision){};
    shared_str (*date_string)(u64 time, int precision){};
    shared_str (*game_time_string_minutes)(){};
    shared_str (*uptime_string)(u32 ms){};
    bool (*hud_tuner_active)(){};
    collide::rq_result& (*hud_ray_query)(){};
    CZoneList* (*create_hud_zones)(){};
    void (*destroy_hud_zones)(CZoneList*& list){};
    // net1246 (G1b.12): свободные функции домена, которые зовут механизмы (CurrentGameUI, SetActorVisibility,
    // sdk_observe_tick, rebind_after_visual_change) - их определения в механизме (domain_hooks.cpp) идут сюда
    CUIGameCustom* (*current_game_ui)(){};
    void (*set_actor_visibility)(u16 who, float value){};
    void (*sdk_observe_tick)(){};
    void (*rebind_after_visual_change)(CGameObject* object){};
};
extern XRGAMEPLAY_DATA hooks_t hooks; // экземпляр - механизм (objects/base/domain_hooks.cpp)

inline void create_managers(CMapManager*& map, CGameTaskManager*& tasks) { hooks.create_managers(map, tasks); }
inline void destroy_managers(CMapManager*& map, CGameTaskManager*& tasks) { hooks.destroy_managers(map, tasks); }
inline CCustomHUD* create_hud() { return hooks.create_hud(); }
inline void render_ui() { hooks.render_ui(); }
inline void reset_storage(CMapManager* map, CGameTaskManager* tasks) { hooks.reset_storage(map, tasks); }
inline void update_map(CMapManager* map, bool parallel) { hooks.update_map(map, parallel); }
inline void update_tasks(CGameTaskManager* tasks) { hooks.update_tasks(tasks); }
inline void on_destroy_begin() { hooks.on_destroy_begin(); }
inline void on_destroy_end(IInputReceiver* level) { hooks.on_destroy_end(level); }
inline bool on_world_sound(u16 dest, NET_Packet& packet) { return hooks.on_world_sound(dest, packet); }
inline void client_update() { hooks.client_update(); }
inline void server_player_update() { hooks.server_player_update(); }
inline bool move_actor(IGameObject* object, const Fvector& pos, const Fvector& dir) { return hooks.move_actor(object, pos, dir); }
inline void debug_render_object(IGameObject* object) { hooks.debug_render_object(object); }
inline void session_terminate(pcstr reason) { hooks.session_terminate(reason); }
inline void sdk_frame() { hooks.sdk_frame(); }
inline bool talk_sound_playing(const CInventoryOwner* partner) { return hooks.talk_sound_playing(partner); }
inline bool sdk_held(u16 id) { return hooks.sdk_held(id); }
inline void debug_map_location(u16 id, pcstr hint) { hooks.debug_map_location(id, hint); }
inline void sdk_selection_render() { hooks.sdk_selection_render(); }
inline void menu_set_error(menu_error e, bool only_if_none) { hooks.menu_set_error(e, only_if_none); }
inline void on_net_stop_ui() { hooks.on_net_stop_ui(); }
inline void hide_top_dialog() { hooks.hide_top_dialog(); }
inline void menu_screenshot_for_save(pcstr path) { hooks.menu_screenshot_for_save(path); }
inline bool sdk_apply_remote_edit(u32 id, const Fvector& position, const Fvector& angles, const Fvector& scale, bool del, bool hide, pcstr visual) { return hooks.sdk_apply_remote_edit(id, position, angles, scale, del, hide, visual); }
inline bool sdk_apply_remote_light(u32 id, bool present, bool active, bool shadow, int type, float r, float g, float b, float brightness, float range, float cone, const Fvector& position, const Fvector& direction) { return hooks.sdk_apply_remote_light(id, present, active, shadow, type, r, g, b, brightness, range, cone, position, direction); }
inline bool move_artefact(IGameObject* object, const Fvector& pos) { return hooks.move_artefact(object, pos); }
inline void set_effector_dof(const Fvector& dof) { hooks.set_effector_dof(dof); }
inline void restore_effector_dof() { hooks.restore_effector_dof(); }
inline bool debug_render_team_base(IGameObject* object) { return hooks.debug_render_team_base(object); }
inline shared_str time_string(u64 time, int precision) { return hooks.time_string(time, precision); }
inline shared_str date_string(u64 time, int precision) { return hooks.date_string(time, precision); }
inline shared_str game_time_string_minutes() { return hooks.game_time_string_minutes(); }
inline shared_str uptime_string(u32 ms) { return hooks.uptime_string(ms); }
inline bool hud_tuner_active() { return hooks.hud_tuner_active(); }
inline collide::rq_result& hud_ray_query() { return hooks.hud_ray_query(); }
inline CZoneList* create_hud_zones() { return hooks.create_hud_zones(); }
inline void destroy_hud_zones(CZoneList*& list) { hooks.destroy_hud_zones(list); }
} // namespace level_game
