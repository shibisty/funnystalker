#pragma once

#include "Engine/xrEngine/engine_api.h" // net1168 (F2): модуль внутри xrEngine
#define XRSCRIPTENGINE_API ENGINE_API
extern "C"
{
typedef struct lua_State lua_State;
typedef struct lua_Debug lua_Debug;
}
