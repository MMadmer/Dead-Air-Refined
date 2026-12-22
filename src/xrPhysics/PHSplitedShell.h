#pragma once

#include "PHShell.h"

class CPHSplitedShell : public CPHShell
{
    float m_max_AABBradius;
    void SetMaxAABBRadius(float size) override { m_max_AABBradius = size; }
protected:
    void Collide() override;
    void get_spatial_params() override;
    void DisableObject() override;

private:
public:
    CPHSplitedShell() { m_max_AABBradius = dInfinity; }
};
