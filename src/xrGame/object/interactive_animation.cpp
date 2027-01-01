#include "StdAfx.h"

#include "object/interactive_animation.h"
#include "object/motion_collision.h"

#include "xrPhysics/PhysicsShell.h"

#include "Include/xrRender/KinematicsAnimated.h"
#include "object/PhysicsShellHolder.h"

interactive_animation::interactive_animation(CPhysicsShellHolder* O, const BlendRef& b)
    : physics_shell_animated(O, false), blend(b)
{
}

bool interactive_animation::collide() const { return physics_shell->sunk() > g_motion_collision->stops_from; }

bool interactive_animation::update(const Fmatrix& xrorm)
{
    if (!blend)
        return false;
    if (!inherited::update(xrorm))
        return false;

    if (blend->playing && collide())
    {
        if (blend->Callback)
            blend->Callback(blend.get());
        // Whoever heard of it may have ended the motion.
        if (blend)
        {
            blend->blendPower *= g_motion_collision->stops_power;
            blend->playing = false;
        }
    }
    return blend && blend->playing;
}
