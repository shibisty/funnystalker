#pragma once
// net1167: макрос экспорта xrEngine отдельно от Engine.h - xr_area.h/xrXRC.h включают модули (рендеры), которые
// Engine.h не подключают.
#include "Core/xrCore/common/Platform.hpp" // XR_EXPORT / XR_IMPORT

#ifndef ENGINE_API
#    ifdef XRAY_STATIC_BUILD
#        define ENGINE_API
#    else
#        ifdef ENGINE_BUILD
#            define ENGINE_API XR_EXPORT
#        else
#            define ENGINE_API XR_IMPORT
#        endif
#    endif
#endif
