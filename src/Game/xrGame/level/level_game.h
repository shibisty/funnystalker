#pragma once
// net1212 (G3.1c-6): домен уровня за швом. CLevel (механизм: сеть, объекты, физика, кадр) не включает доменные
// заголовки (актёр, карта, задания, торговля, меню, обучение, mp-проекции) - он зовёт эти функции, а их тело
// (level_game.cpp, DOMAIN в game_layers.py) знает доменные типы. Это корень композиции домена уровня.
// типы ядра (u16, Fvector, pcstr) - из pch

class CMapManager;
class CGameTaskManager;
class CCustomHUD;
class CZoneList;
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
} // namespace level_game
