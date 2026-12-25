#pragma once

#include "object/physics_shell_animated.h"
#include "xrCore/Animation/Blends.h"

class CPhysicsShellHolder;

class interactive_animation : public physics_shell_animated
{
    using inherited = physics_shell_animated;
    BlendRef blend;

public:
    interactive_animation(CPhysicsShellHolder* ca, const BlendRef& b);

    bool update(const Fmatrix& xrorm);

private:
    bool collide() const;
};
