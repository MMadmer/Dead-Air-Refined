#include "StdAfx.h"
#include "object/physics_shell_animated.h"
#include "object/motion_collision.h"

#include "xrPhysics/PhysicsShell.h"

#include "Include/xrRender/Kinematics.h"
#include "object/PhysicsShellHolder.h"

physics_shell_animated::physics_shell_animated(CPhysicsShellHolder* O, bool _update_velocity)
    : update_velocity(_update_velocity)
{
    physics_shell = P_build_Shell((IPhysicsShellHolder*)(O), true, (BONE_P_MAP*)nullptr, true);
    physics_shell->ToAnimBonesPositions();
    physics_shell->DisableCollision();
    physics_shell->SetAnimated(true);
}

bool physics_shell_animated::update(const Fmatrix& xrorm)
{
    VERIFY(physics_shell);

    if (update_velocity)
        physics_shell->AnimToVelocityState(Device.fTimeDelta, g_free_bodies->fastest * g_motion_collision->let_go_speed,
            g_free_bodies->fastest_turn * g_motion_collision->let_go_spin);

    physics_shell->mXFORM.set(xrorm);
    physics_shell->PKinematics()->CalculateBones();
    physics_shell->ToAnimBonesPositions();
    return true;
}

physics_shell_animated::~physics_shell_animated() { destroy_physics_shell(physics_shell); }
