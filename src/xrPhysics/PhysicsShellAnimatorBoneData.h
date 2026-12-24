#pragma once

#include "PHShell.h"

// A bone of the shell the animation leads: where its body is held, and where it goes from there.
struct CPhysicsShellAnimatorBoneData
{
    struct Place
    {
        dQuaternion turn;
        Fvector centre; // of the mass

        bool near_to(const Place& other) const;
    };

    dJointID m_anim_fixed_dJointID;
    CPHElement* m_element;
    Place m_held;
    Place m_target;

    Place place_of(const Fmatrix& object, const Fmatrix& bone) const;
    void go(float share);
};
