#pragma once

#include "Core/xrCore/common/Common.hpp"

#ifdef _EDITOR
#include "Apps/editors/ECore/stdafx.h"
#else

#if 1//ndef NDEBUG
#ifndef INGAME_EDITOR
#define INGAME_EDITOR
#endif // #ifndef INGAME_EDITOR
#endif // #ifndef NDEBUG

#ifdef XR_PLATFORM_WINDOWS
#   define IMGUI_ENABLE_VIEWPORTS
#endif

#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/_std_extensions.h"

#define ECORE_API

// Our headers
#include "Engine.h"
#include "defines.h"
#ifndef NO_XRLOG
#include "Core/xrCore/log.h"
#endif
#include "device.h"
#include "Core/xrCore/FS.h"

#include "Engine/xrEngine/xrXRC.h"

#include "Engine/xrEngine/api/sound/Sound.h"

extern ENGINE_API CInifile* pGameIni;

#endif // _EDITOR
