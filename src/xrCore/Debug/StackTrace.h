#pragma once

// Exported: xrSdk walks the engine thread from a captured CONTEXT (hang dump).
XRCORE_API xr_vector<xr_string> BuildStackTrace(u16 maxFramesCount = 512);

#ifdef XR_PLATFORM_WINDOWS
XRCORE_API xr_vector<xr_string> BuildStackTrace(PCONTEXT threadCtx, u16 maxFramesCount);
#endif
