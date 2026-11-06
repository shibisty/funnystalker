#pragma once

#include "xr_types.h"
#include "_rect.h"
#include "_plane.h"
#include "_vector2.h"
#include "_vector3d.h"
#include "_color.h"
#include "_std_extensions.h"
#include "xrMemory.h"
#include "Core/xrCore/common/xr_array.h"
#include "Core/xrCore/common/xr_vector.h"
#include "Core/xrCore/common/xr_map.h"
#include "Core/xrCore/common/xr_set.h"
#include "Core/xrCore/common/xr_stack.h"
#include "Core/xrCore/common/xr_list.h"
#include "Core/xrCore/common/xr_deque.h"
#include "xrstring.h"
#include "Core/xrCore/common/xr_string.h"
#include "Core/xrCore/common/xr_unordered_map.h"
#include "xrDebug_macros.h" // only for pragma todo. Remove once handled.

#pragma todo("tamlin: This header includes pretty much every std collection there are. Compiler-hog! FIX!")

#include "Core/xrCore/common/predicates.h"

// tamlin: TODO (low priority, for a rainy day): Rename these macros from DEFINE_* to DECLARE_*
// Xottab_DUTY: TODO: or maybe use Im-Dex variant (Get rid of this DEFINE macroses)

// STL extensions
#include "FixedVector.h"
#include "buffer_vector.h"
