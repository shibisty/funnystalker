#pragma once

#include "Core/xrCore/common/xr_vector.h"
#include "Core/xrCore/common/xr_deque.h"

// Render-facing data of a statistics graph (architecture step 2b.3c).
// CStatGraph (engine) derives from it; the renderer draws from it and never
// sees the engine class.
struct StatGraphData
{
    enum EStyle
    {
        stBar,
        stCurve,
        stBarLine,
        stPoint,
        stVert,
        stHor,
    };

    struct SElement
    {
        u32 color;
        float data;
        SElement(float d, u32 clr)
        {
            color = clr;
            data = d;
        }
    };
    using ElementsDeq = xr_deque<SElement>;

    struct SSubGraph
    {
        EStyle style;
        ElementsDeq elements;
        SSubGraph(EStyle s) { style = s; };
        void SetStyle(EStyle s) { style = s; };
    };
    using SubGraphVec = xr_vector<SSubGraph>;
    SubGraphVec subgraphs;

    float mn, mx;
    u32 max_item_count;
    Fvector2 lt, rb;
    Ivector2 grid;
    Fvector2 grid_step;
    u32 grid_color;
    u32 base_color;
    u32 rect_color;
    u32 back_color;

    struct SMarker
    {
        EStyle m_eStyle;
        float m_fPos;
        u32 m_dwColor;
    };
    using MarkersDeq = xr_deque<SMarker>;
    MarkersDeq m_Markers;
};
