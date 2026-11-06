#pragma once

#include "r_constants.h"

#if defined(USE_DX11)
#include "Engine/Render/xrRender/rhi/dx11r_constants_cache.h"
#else
#   error No graphics API selected or enabled!
#endif
