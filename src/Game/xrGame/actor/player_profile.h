#pragma once
// net1276 (GS1): профиль игрока - персонаж и его предметы, отдельно от мира (game_plan GS). Файл
// `$game_saves$/<сейв>.player.ltx` (текст, читается глазами). Только состояние: свойства предметов при загрузке берутся из
// блюпринта и секции. GS1 - запись при сохранении и сверка при загрузке (лог); net1277 (GS2) - инвентарь при загрузке создаётся из
// профиля (предметы сейва мира снимаются).
#include <functional>
class CActor;
class CSE_Abstract;

namespace player_profile
{
constexpr u32 version = 1;
// пишет профиль актёра в файл path (полный путь)
void write(CActor& actor, pcstr path);
// сверяет профиль из файла с живым актёром, расхождения - в лог; true - совпало
bool check(CActor& actor, pcstr path);
// зовёт CActor::UpdateCL: отложенная сверка после загрузки сейва (инвентарь должен успеть прийти)
void tick(CActor& actor);

// net1431 (doc/world_layers_plan.md, шаг 4): игрок входит в мир со своим профилем. Для игрока, тело которого
// создаёт сервер (второй игрок, хост без записи в симуляции): `$game_saves$/players/<имя>.player.ltx`.
// spawn(секция, заполнить) создаёт предмет в инвентаре нового тела и возвращает его id (u16(-1) - не создан);
// заполнить(сущность) кладёт в пакет спавна состояние из профиля.
using item_spawner = std::function<u16(pcstr section, const std::function<void(CSE_Abstract&)>& fill)>;
// true - профиль есть и применён: предметы созданы, состояние персонажа и деньги придут, когда тело появится
bool enter_from_profile(pcstr player_name, u16 actor_id, const item_spawner& spawn);
// net1432: сохранить профиль одного игрока сейчас, без сохранения мира (игрок выходит). false - тела нет на
// уровне или игрок мёртв (прежний профиль остаётся)
bool save_player(u16 actor_id);
// net1433: периодическое сохранение профилей удалённых игроков (сбой сервера не должен стоить им часа игры);
// возвращает число записанных
u32 save_remote_players();
// место игрока из профиля; true - профиль есть и игрок сохранялся на этом уровне
bool saved_place(pcstr player_name, pcstr level_name, Fvector& position);
} // namespace player_profile
