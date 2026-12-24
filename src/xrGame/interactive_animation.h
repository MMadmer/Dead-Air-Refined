#pragma once

#include "physics_shell_animated.h"

class CBlend;

class interactive_animation : public physics_shell_animated
{
    using inherited = physics_shell_animated;
    CBlend* blend;

public:
    interactive_animation(CPhysicsShellHolder* ca, CBlend* b);

    bool update(const Fmatrix& xrorm);

private:
    bool collide() const;
};
