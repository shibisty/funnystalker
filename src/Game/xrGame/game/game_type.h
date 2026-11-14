#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA

XRGAMEPLAY_API bool OnServer() noexcept;
XRGAMEPLAY_API bool OnClient() noexcept;
XRGAMEPLAY_API bool IsGameTypeSingle() noexcept;

// net1242 (G1b.4): сложность одиночной игры - её читают механизмы (стрельба НПС, ShootingObject), не только режим;
// определение - game_type.cpp (механизм), таблица имён difficulty_type_token - game_cl_single.cpp (домен)
enum ESingleGameDifficulty : u32
{
    egdNovice = 0,
    egdStalker = 1,
    egdVeteran = 2,
    egdMaster = 3,
    egdCount
};
extern XRGAMEPLAY_DATA ESingleGameDifficulty g_SingleGameDifficulty;
