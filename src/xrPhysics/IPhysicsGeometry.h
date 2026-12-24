#pragma once

class IPhysicsGeometry
{
public:
    virtual void get_xform(Fmatrix& form) const = 0;
    virtual void get_Box(Fmatrix& form, Fvector& sz) const = 0;
    virtual bool collide_fluids() const = 0;
};
