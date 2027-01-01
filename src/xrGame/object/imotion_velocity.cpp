#include "StdAfx.h"
#include "object/imotion_velocity.h"
#include "object/motion_collision.h"

#include "xrPhysics/PhysicsShell.h"

void imotion_velocity::state_start()
{
    VERIFY(shell);
    inherited::state_start();
    if (!is_enabled())
        return;
    shell->set_ApplyByGravity(false, this);

}

void imotion_velocity::state_end()
{
    VERIFY(shell);
    inherited::state_end();
    shell->AnimToVelocityState(Device.fTimeDelta, g_free_bodies->fastest * g_motion_collision->let_go_speed,
        g_free_bodies->fastest_turn * g_motion_collision->let_go_spin);
    shell->set_ApplyByGravity(true, this);
}

void imotion_velocity::collide() {}
void imotion_velocity::move_update()
{
    VERIFY(shell);
    if (!shell->AnimToVelocityState(Device.fTimeDelta, g_motion_collision->led_speed * g_free_bodies->fastest,
            g_motion_collision->led_spin * g_free_bodies->fastest_turn))
        flags.set(fl_switch_dm_toragdoll, TRUE);
    Fmatrix sv;
    sv.set(shell->mXFORM);
    shell->InterpolateGlobalTransform(&shell->mXFORM);
    shell->mXFORM.set(sv);
}
