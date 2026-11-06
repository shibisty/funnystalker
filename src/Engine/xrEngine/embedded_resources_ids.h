#pragma once

// Ids of the resources the engine pulls out of the host executable's
// resource section (icons, splash). The executable's .rc (xr_3da/resource.h)
// defines the same values; keep them in sync. Owned here because the engine
// is the consumer - the exe only carries the bytes. (architecture step 2c)
#define IDI_ICON_COP 111
#define IDI_ICON_CS  112
#define IDI_ICON_SOC 113
#define IDB_SPLASH   116
