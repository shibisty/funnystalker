#pragma once
// net1166: макрос экспорта xrCore отдельно от xrCore.h - заголовки математики (_vector3d.h, _matrix.h, common/math_funcs.h)
// теперь объявляют XRCORE_API и могут попасть в единицу трансляции раньше xrCore.h.
#include "Core/xrCore/common/Platform.hpp" // XR_EXPORT / XR_IMPORT

#ifndef XRCORE_API
#   ifdef XRAY_STATIC_BUILD
#       define XRCORE_API
#   else
#       ifdef XRCORE_EXPORTS
#           define XRCORE_API XR_EXPORT
#       else
#           define XRCORE_API XR_IMPORT
#           define TRACY_IMPORTS
#       endif
#   endif
#endif
