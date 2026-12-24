// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Include/xrRender/Kinematics.h"

// The two bones that aim what is mounted on a model: one turns about its own X, the other about its own Y.
class MountedTurn
{
    poses::LayerId m_x{};
    poses::LayerId m_y{};

public:
    void declare(IKinematics& model, const u16 x_bone, const u16 y_bone)
    {
        release(model);
        m_x = model.AddLayer({.bone = x_bone, .kind = poses::LayerKind::BoneTurn});
        m_y = model.AddLayer({.bone = y_bone, .kind = poses::LayerKind::BoneTurn});
    }

    void release(IKinematics& model)
    {
        model.RemoveLayer(m_x);
        model.RemoveLayer(m_y);
    }

    void turn(IKinematics& model, const float x, const float y) const
    {
        model.SetLayer(m_x, Fmatrix().rotateX(x));
        model.SetLayer(m_y, Fmatrix().rotateY(y));
    }
};
