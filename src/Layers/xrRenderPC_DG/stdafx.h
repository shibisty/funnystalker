#pragma once
// net418 (B4, DG фаза 1, doc/render_plan.md): DG = R4 под своим именем. Пока код не разошёлся, модуль собирает
// те же исходники (Layers/xrRender, xrRenderDX11, xrRender_R2 и файлы xrRenderPC_R4) с RENDER_NAMESPACE=render_dg;
// свой файл появляется только при первом расхождении (copy-on-write).
#include "../xrRenderPC_R4/stdafx.h"
