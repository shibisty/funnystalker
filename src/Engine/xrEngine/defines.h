#pragma once

#ifdef DEBUG
ENGINE_API extern bool bDebug;
#else
#define bDebug 0
#endif

extern ENGINE_API bool CallOfPripyatMode;
extern ENGINE_API bool ClearSkyMode;
extern ENGINE_API bool ShadowOfChernobylMode;

// Ключ -sdk. Это не режим совместимости с игрой, а режим работы: движок
// поднимается как часть редактора, а не как игра. Пока он меняет ровно две
// вещи - встроенный ImGui-IDE стартует видимым, и включаются инструменты
// редактирования, которым в игре делать нечего.
extern ENGINE_API bool SdkMode;

// textures
ENGINE_API extern int psTextureLOD;

#include "Engine/xrEngine/api/engine/DeviceFlags.h" // rs* flags, DeviceMode (contract)

ENGINE_API extern DeviceMode psDeviceMode;
ENGINE_API extern Flags32 psDeviceFlags;

#include "Core/xrCore/common/FSMacros.hpp"
