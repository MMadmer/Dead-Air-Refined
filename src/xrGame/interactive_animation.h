#pragma once

#include "physics_shell_animated.h"

class CGameObject;
class CBlend;

class interactive_animation : public physics_shell_animated
{
    using inherited = physics_shell_animated;
    CBlend* blend;

public:
    interactive_animation(CPhysicsShellHolder* ca, CBlend* b);
    ~interactive_animation() override;

public:
    virtual bool update(const Fmatrix& xrorm);

private:
    void create_shell(CPhysicsShellHolder* O) override;
    bool collide();
    static void contact_callback(bool& do_collide, SPHContact& contact);
};
