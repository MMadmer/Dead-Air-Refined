#pragma once

#include "xr_collide_defs.h"
#include "xrCore/_fbox.h"
#include "xrCore/_sphere.h"

enum ECollisionFormType
{
    cftObject,
    cftShape
};

//----------------------------------------------------------------------
// Class : CXR_CFObject
// Purpose : stores collision form
//----------------------------------------------------------------------
class ICollisionForm
{
    friend class CObjectSpace;

protected:
    IGameObject* owner; // the object that has the form
    u32 dwQueryID;

    Fbox bv_box; // the object's bounds in its own space
    Fsphere bv_sphere;
private:
    ECollisionFormType m_type;

public:
    ICollisionForm(IGameObject* _owner, ECollisionFormType tp)
      : owner(_owner), m_type(tp)
    {
        bv_sphere.identity();
    }

    virtual ~ICollisionForm() = default;

    virtual bool _RayQuery(const collide::ray_defs& Q, collide::rq_results& R) = 0;

    IC IGameObject* Owner() const { return owner; }
    const Fbox& getBBox() const { return bv_box; }
    float getRadius() const { return bv_sphere.R; }
    const Fsphere& getSphere() const { return bv_sphere; }
    ECollisionFormType Type() const { return m_type; }
};
