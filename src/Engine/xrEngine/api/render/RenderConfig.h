#pragma once

// Render configuration constants shared by the engine and the renderer
// (was xrEngine/Engine.h). Kept macro-free of any engine type so the
// lowest contract headers (vis_common.h) can include it.
#define R__NUM_SUN_CASCADES         (4u) // csm/s.ligts; net453: 3 -> 4 (новый путь каскадов: 20/50/140/400 м)
#define R__NUM_AUX_CONTEXTS         (1u) // rain/s.lights
#define R__NUM_PARALLEL_CONTEXTS    (R__NUM_SUN_CASCADES + R__NUM_AUX_CONTEXTS)
#define R__NUM_CONTEXTS             (R__NUM_PARALLEL_CONTEXTS + 1/* imm */)

// near planes (engine builds the projections, renderer needs them for culling / HUD)
constexpr float VIEWPORT_NEAR = 0.2f;
constexpr float HUD_VIEWPORT_NEAR = 0.05f;
