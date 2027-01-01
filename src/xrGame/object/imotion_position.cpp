#include "StdAfx.h"
#include "object/imotion_position.h"
#include "object/motion_collision.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrPhysics/MathUtils.h"
#include "Include/xrRender/Kinematics.h"
#include "object/PhysicsShellHolder.h"
#include "xrEngine/game_object_space.h"
#include "object/GameObject.h"

namespace detail::imotion_position
{
static float depth = 0;
}

imotion_position::imotion_position() : interactive_motion(), time_to_end(0.f)
{
}

[[maybe_unused]]
static void interactive_motion_diag(LPCSTR message, const CBlend& b, CPhysicsShell* s, float time_left)
{
}

void imotion_position::interactive_motion_diagnostic(LPCSTR message)
{
}
void imotion_position::state_start()
{
    VERIFY(shell);
    inherited::state_start();

    IKinematics* K = shell->PKinematics();
    IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(shell->PKinematics());
    VERIFY(KA);
    KA->LL_HoldTracks(true);
    m_moved_at = Device.dwTimeGlobal;
    m_ahead = 0.f;

    // The motion was just begun, on every part of the body it moves.
    blend = {};
    for (u32 i = 0; i < KA->LL_PartBlendsCount(0); ++i)
    {
        if (const BlendRef played = KA->LL_PartBlend(0, i); played->Callback == anim_callback)
            blend = played;
    }
    VERIFY(blend);
    const CBlend& B = *blend;

    time_to_end = B.timeTotal - (SAMPLE_SPF + EPS) - B.timeCurrent;
    time_to_end /= B.speed;

    if (!is_enabled())
        return;
    CPhysicsShellHolder* obj = static_cast<CPhysicsShellHolder*>(shell->get_ElementByStoreOrder(0)->PhysicsRefObject());
    VERIFY(obj);
    obj->processing_activate();
    shell->Disable();
    shell->EnabledCallbacks(FALSE);
    // The motion turns the root by the angle it is played at. The root of the model, which is not the root of the shell.
    Fquaternion turn;
    turn.rotation(Fvector().set(0, 1, 0), angle);
    m_root_turn = K->AddLayer({.bone = 0, .kind = poses::LayerKind::MotionTurn, .motion = blend,
        .value = Fmatrix().rotation(turn)});

    shell->mXFORM.set(obj->XFORM());
    K->HoldPose(true);
    collide_not_move(*KA);
    if (flags.test(fl_switch_dm_toragdoll))
    {
        interactive_motion_diagnostic("stoped immediately");
        switch_to_free();
        flags.set(fl_not_played, TRUE);
        return;
    }
    move(float(Device.dwTimeDelta) / 1000, *KA);
    if (flags.test(fl_switch_dm_toragdoll))
        switch_to_free();
}

void imotion_position::state_end()
{
    VERIFY(shell);
    inherited::state_end();

    CPhysicsShellHolder* obj = static_cast<CPhysicsShellHolder*>(shell->get_ElementByStoreOrder(0)->PhysicsRefObject());
    VERIFY(obj);
    obj->processing_deactivate();
    shell->Enable();
    shell->setForce(Fvector().set(0.f, 0.f, 0.f));
    shell->setTorque(Fvector().set(0.f, 0.f, 0.f));

    shell->AnimToVelocityState(g_motion_collision->end_delta(),
        g_free_bodies->fastest * g_motion_collision->let_go_speed,
        g_free_bodies->fastest_turn * g_motion_collision->let_go_spin);
    IKinematics* K = shell->PKinematics();
    K->HoldPose(false);
    K->RemoveLayer(m_root_turn);
    shell->EnabledCallbacks(TRUE);

    IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(shell->PKinematics());
    VERIFY(KA);
    KA->LL_HoldTracks(false);

    u16 root = K->LL_GetBoneRoot();
    if (root != 0)
    {
        K->LL_GetTransform(0).set(Fidentity);
        K->LL_SetBoneVisible(0, FALSE, FALSE);
        u16 bip01 = K->LL_BoneID(g_motion_collision->people_root);
        if (bip01 != BI_NONE && bip01 != root)
        {
            K->LL_GetTransform(bip01).set(Fidentity);
            K->LL_SetBoneVisible(bip01, FALSE, FALSE);
        }
    }

    K->CalculateBones_Invalidate();
    K->CalculateBones(true);
}

void imotion_position::move_update()
{
    VERIFY(shell);
    IKinematics* K = shell->PKinematics();
    VERIFY(K);

    if (const u32 passed = Device.dwTimeGlobal - m_moved_at)
    {
        m_moved_at = Device.dwTimeGlobal;
        move(float(passed) / 1000.f, *K->dcast_PKinematicsAnimated());
    }
    K->CalculateBones_Invalidate();
    K->CalculateBones();
}
void imotion_position::force_calculate_bones(IKinematicsAnimated& KA)
{
    IKinematics* K = shell->PKinematics();
    VERIFY(K);
    VERIFY(K == smart_cast<IKinematics*>(&KA));
    K->HoldPose(false);

    K->PlaceBones(m_ahead);

    if (UpdateCallback told = K->GetUpdateCallback())
    {
        u16 sv_root = K->LL_GetBoneRoot();
        K->LL_SetBoneRoot(0);
        told(K);
        K->LL_SetBoneRoot(sv_root);
    }
    K->HoldPose(true);
}
float imotion_position::advance_animation(float dt, IKinematicsAnimated& KA)
{
    time_to_end -= dt;
    m_ahead += dt;
    if (!blend || blend->timeCurrent + m_ahead * blend->speed > blend->timeTotal - (SAMPLE_SPF + EPS))
        flags.set(fl_switch_dm_toragdoll, TRUE);

    force_calculate_bones(KA);

    shell->Disable();
    return dt;
}

float imotion_position::collide_animation(float dt, IKinematicsAnimated& k)
{
    using namespace ::detail::imotion_position;

    advance_animation(dt, k);
    shell->ToAnimBonesPositions();
    depth = shell->sunk();
    return dt;
}

void imotion_position::collide_not_move(IKinematicsAnimated& KA)
{
    motion_collide(g_motion_collision->end_delta(), KA);
    m_ahead = 0.f;
}

// The body goes along its motions in small steps and looks at each what it runs into; the motions follow it at the end.
void imotion_position::move(float dt, IKinematicsAnimated& KA)
{
    VERIFY(shell);
    const float max_collide_timedelta = g_motion_collision->step;
    float collide_dt = dt;
    u32 iterations = 1;

    if (dt > max_collide_timedelta)
    {
        float f_iterations = ceil(dt / max_collide_timedelta);
        VERIFY(f_iterations > 0.f);
        collide_dt = dt / f_iterations;
        iterations = u32(f_iterations);
    }

    for (u32 i = 0; i < iterations; ++i)
    {
        float ad = 0.f;
        const float stands = m_ahead;
        if (!flags.test(fl_switch_dm_toragdoll))
            ad = motion_collide(collide_dt, KA);
        if (!!flags.test(fl_switch_dm_toragdoll))
        {
            m_ahead = stands;
            time_to_end -= ad;
            force_calculate_bones(KA);
            shell->ToAnimBonesPositions();

            advance_animation(g_motion_collision->end_delta(), KA);
            break;
        }
    }
    KA.LL_AdvanceTracks(std::exchange(m_ahead, 0.f));
}

float imotion_position::motion_collide(float dt, IKinematicsAnimated& KA)
{
    using namespace ::detail::imotion_position;

    VERIFY(shell);
    const float depth_resolve = g_motion_collision->deepest;
    const float collide_adwance_delta = g_motion_collision->ahead_delta();

    float advance_time = collide_animation(dt, KA);

    if (time_to_end < (g_motion_collision->step + g_motion_collision->end_delta()))
    {
        interactive_motion_diagnostic(make_string("motion_collide 0: stoped: time out, time delta %f", dt).c_str());
        flags.set(fl_switch_dm_toragdoll, TRUE);
        return advance_time;
    }
    if (depth > depth_resolve)
    {
        const float stands = m_ahead;
        float depth0 = depth;
        advance_time += collide_animation(collide_adwance_delta, KA);

        if (depth > depth0)
        {
            interactive_motion_diagnostic(make_string("motion_collide 1: stoped: colide, depth %f", depth).c_str());
            flags.set(fl_switch_dm_toragdoll, TRUE);
        }
        else
        {
            depth0 = depth;
            advance_time += collide_animation(collide_adwance_delta, KA);

            if (depth > depth_resolve)
            {
                interactive_motion_diagnostic(make_string("motion_collide 2: stoped: colide, depth %f", depth).c_str());
                flags.set(fl_switch_dm_toragdoll, TRUE);
            }
        }
        m_ahead = stands;
        time_to_end += (dt - advance_time);
        advance_time += (dt - advance_time);
        force_calculate_bones(KA);
        shell->ToAnimBonesPositions();
    }
    return advance_time;
}
