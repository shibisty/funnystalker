#pragma once
// net1276 (GS1): профиль игрока - персонаж и его предметы, отдельно от мира (game_plan GS). Файл
// `$game_saves$/<сейв>.player.ltx` (текст, читается глазами). Только состояние: свойства предметов при загрузке берутся из
// блюпринта и секции. GS1 - запись при сохранении и сверка при загрузке (лог); net1277 (GS2) - инвентарь при загрузке создаётся из
// профиля (предметы сейва мира снимаются).
class CActor;

namespace player_profile
{
constexpr u32 version = 1;
// пишет профиль актёра в файл path (полный путь)
void write(CActor& actor, pcstr path);
// сверяет профиль из файла с живым актёром, расхождения - в лог; true - совпало
bool check(CActor& actor, pcstr path);
// зовёт CActor::UpdateCL: отложенная сверка после загрузки сейва (инвентарь должен успеть прийти)
void tick(CActor& actor);
} // namespace player_profile
