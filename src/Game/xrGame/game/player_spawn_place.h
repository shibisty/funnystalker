#pragma once

// net1435 (пакет 14): где сервер ставит тело игрока - выбор источника точки появления.
// Вынесено из game_sv_Single::spawn_player_actor, чтобы проверяться тестами без xrGame.dll. Зависимостей нет.
//
// Порядок: возрождение - рядом с хостом; вход в игру - стартовая точка игры; нет её - рядом с хостом; нет и
// хоста (уровень без симуляции) - точка возрождения уровня (level.game); нет и её - начало координат.

namespace player_spawn
{
enum class place
{
    next_to_host,   // рядом с актёром хоста, на его вершинах графов
    start_position, // стартовая точка игры (актёр из all.spawn)
    respawn_point,  // первая точка возрождения уровня
    level_origin,   // начало координат
};

// at_start - игрок входит в игру (не возрождение); host_actor - у хоста есть тело и игрок - не сам хост;
// start_known - стартовая точка известна и сущность игрока умеет хранить вершины графов;
// respawn_points - у уровня есть хотя бы одна точка возрождения.
constexpr place choose(bool at_start, bool host_actor, bool start_known, bool respawn_points)
{
    if (!at_start && host_actor)
        return place::next_to_host;
    if (start_known)
        return place::start_position;
    if (host_actor)
        return place::next_to_host;
    return respawn_points ? place::respawn_point : place::level_origin;
}

// Пояснение для журнала (дописывается к координатам).
constexpr const char* describe(place value)
{
    switch (value)
    {
    case place::next_to_host:   return " (next to host)";
    case place::start_position: return " (start position)";
    case place::respawn_point:  return " (level respawn point)";
    default:                    return " (level origin - no respawn points in level.game)";
    }
}
} // namespace player_spawn
