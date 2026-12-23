#include "StdAfx.h"

#include "interactive_animation.h"

#include "xrPhysics/PhysicsShell.h"
#include "xrPhysics/MathUtils.h"

#include "Include/xrRender/KinematicsAnimated.h"

namespace detail::interactive_animation
{
static float depth = 0;
}

interactive_animation::interactive_animation(CPhysicsShellHolder* O, CBlend* b)
    : physics_shell_animated(O, false), blend(b)
{
}

interactive_animation::~interactive_animation() {}
bool interactive_animation::collide()
{
    using namespace ::detail::interactive_animation;

    depth = 0;
    physics_shell->CollideAll();
    if (depth > 0.05f)
        return true;
    return false;
}
bool interactive_animation::update(const Fmatrix& xrorm)
{
    if (!blend)
        return false;
    if (!inherited::update(xrorm))
        return false;

    if (blend->playing && collide())
    {
        if (blend->Callback)
            blend->Callback(blend);
        blend->blendPower *= 0.5f;
        blend->playing = false;
    }
    if (!blend->playing)
    {
        blend = nullptr;
        return false;
    }
    return true;
}

void interactive_animation::contact_callback(bool& /**do_collide**/, SPHContact& contact)
{
    using namespace ::detail::interactive_animation;

    if (!contact.other.shape || contact.other.holder != contact.own.holder)
        save_max(depth, contact.depth);
}

void interactive_animation::create_shell(CPhysicsShellHolder* O)
{
    inherited::create_shell(O);
    physics_shell->add_ObjectContactCallback(contact_callback);
}
