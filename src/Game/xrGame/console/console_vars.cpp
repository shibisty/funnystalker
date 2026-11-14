// net1241 (G1b, шаг 2): переменные консоли, которые читают механизмы (ИИ, A-Life, сеть, инвентарь, отладка уровня).
// Раньше определялись в console_commands*.cpp (домен - команды игры), и механизм линковался с доменом через них
// (tools/deps/gameplay_link.py). Команды остались в домене и ссылаются сюда через extern.
#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "ai/mt_config.h"

XRGAMEPLAY_DATA string_path g_last_saved_game;
XRGAMEPLAY_DATA int g_normalize_mouse_sens = 0;
XRGAMEPLAY_DATA int g_normalize_upgrade_mouse_sens = 0;
XRGAMEPLAY_DATA float g_aim_predict_time = 0.40f;
XRGAMEPLAY_DATA Flags32 g_mt_config = {mtLevelPath | mtDetailPath | mtObjectHandler | mtSoundPlayer | mtAiVision | mtBullets |
    mtLUA_GC | mtLevelSounds | mtALife | mtMap};
XRGAMEPLAY_DATA int g_AI_inactive_time = 0;
XRGAMEPLAY_DATA Flags32 g_uCommonFlags;
XRGAMEPLAY_DATA int g_dwEventDelay = 0; // NET_Queue.h
#ifdef DEBUG
XRGAMEPLAY_DATA Flags32 dbg_net_Draw_Flags{};
XRGAMEPLAY_DATA BOOL g_bDebugNode = FALSE;
XRGAMEPLAY_DATA u32 g_dwDebugNodeSource = 0;
XRGAMEPLAY_DATA u32 g_dwDebugNodeDest = 0;
#endif
XRGAMEPLAY_DATA u32 g_wpn_state_events = 0; // net1246 (G1b.11): счётчик событий оружия (читает Level) - из Weapon.cpp
