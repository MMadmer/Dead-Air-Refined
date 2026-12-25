#pragma once

#include "Common/math/Volume.h"

#ifndef ShapeDataH
#define ShapeDataH
#include "xrCore/xr_types.h"
#include "xrCore/_sphere.h"
#include "xrCore/_matrix.h"
#include "xrCommon/xr_vector.h"
#include "Common/math/Volume.h"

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

    Volume volume() const
    {
        Volume volume;
        for (const shape_def& shape : shapes)
            volume.add(shape.type == cfSphere ? Volume::Part(shape.data.sphere) : Volume::Part(shape.data.box));
        return volume;
    }
};

#endif
