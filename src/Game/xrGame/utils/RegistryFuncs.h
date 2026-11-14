#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API

bool ReadRegistry_StrValue(LPCSTR rKeyName, char* value);
void WriteRegistry_StrValue(LPCSTR rKeyName, const char* value);

u32 ReadRegistry_BinaryValue(LPCSTR rKeyName, u8* buffer_dest, u32 const buffer_size);
void WriteRegistry_BinaryValue(LPCSTR rKeyName, u8 const* buffer_src, u32 const buffer_size);

void ReadRegistry_DWValue(LPCSTR rKeyName, DWORD& value);
void WriteRegistry_DWValue(LPCSTR rKeyName, const DWORD& value);

// net181: имя игрока. Раньше жило в ui/UICDkey.cpp рядом с CD-key GameSpy, длина
// ограничивалась GP_UNIQUENICK_LEN (21) из GameSpy SDK.
constexpr u32 player_name_max_length = 20;
XRGAMEPLAY_API void GetPlayerName_FromRegistry(char* name, u32 const name_size);
XRGAMEPLAY_API void WritePlayerName_ToRegistry(pstr name);
