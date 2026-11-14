#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API
#ifndef AI_DEBUG_VARIABLES_H_INCLUDED
#define AI_DEBUG_VARIABLES_H_INCLUDED

namespace ai_dbg
{
XRGAMEPLAY_API void set_var(const char* name, float value);
XRGAMEPLAY_API void show_var(const char* name);
XRGAMEPLAY_API bool get_var(const char* name, float& value);
XRGAMEPLAY_API bool get_var(const char* name, u32& value);
XRGAMEPLAY_API bool get_var(const char* name, bool& value);

} // namespace ai_dbg

#endif // AI_DEBUG_VARIABLES_H_INCLUDED
