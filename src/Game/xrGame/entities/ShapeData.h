#pragma once
#ifndef ShapeDataH
#define ShapeDataH
#include "Core/xrCore/xr_types.h"
#include "Core/xrCore/_sphere.h"
#include "Core/xrCore/_matrix.h"
#include "Core/xrCore/common/xr_vector.h"

struct CShapeData
{
    enum
    {
        cfSphere = 0,
        cfBox
    };

    union shape_data
    {
        Fsphere sphere;
        Fmatrix box;
    };

    struct shape_def
    {
        u8 type;
        shape_data data;
    };
    using ShapeVec = xr_vector<shape_def>;
    ShapeVec shapes;
};

#endif
