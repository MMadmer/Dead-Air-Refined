#include "StdAfx.h"

#include "object/character_shell_control.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"

#include "xrPhysics/PhysicsShell.h"

#include "object/Level.h"
#include "base/Hit.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "object/space_restrictor.h"

#ifdef DEBUG
extern BOOL death_anim_debug;
#endif // DEBUG

void character_shell_control::Load(LPCSTR section)
{
    hinge_force_factor1 = pSettings->r_float(section, "ph_skeleton_hinger_factor1");
    skel_ddelay = pSettings->r_float(section, "ph_skeleton_ddelay");
    skel_fatal_impulse_factor = pSettings->r_float(section, "ph_skel_fatal_impulse_factor");
    character_have_wounded_state = pSettings->r_bool(section, "ph_character_have_wounded_state");
    pelvis_factor_low_pose_detect = pSettings->r_float(section, "ph_pelvis_factor_low_pose_detect");
    if (pSettings->line_exist(section, "ph_skel_shot_up_factor"))
        m_shot_up_factor = pSettings->r_float(section, "ph_skel_shot_up_factor");
    if (pSettings->line_exist(section, "ph_after_death_velocity_factor"))
        m_after_death_velocity_factor = pSettings->r_float(section, "ph_after_death_velocity_factor");
}

void character_shell_control::set_kill_hit(SHit& H) const
{
    Fvector& dir = H.dir;
    if (!fis_zero(m_shot_up_factor) && H.type() != ALife::eHitTypeExplosion)
    {
        dir.y += m_shot_up_factor;
        dir.normalize();
    }
}

void character_shell_control::set_fatal_impulse(SHit& H) const
{
    if (!m_was_wounded)
    {
        H.impulse *= (H.type() == ALife::eHitTypeExplosion ? 1.f : skel_fatal_impulse_factor);
    }
}

void character_shell_control::apply_start_velocity_factor(IGameObject* who, Fvector& velocity) const
{
    velocity.mul(1.3f);
    velocity.mul(1.25f * m_after_death_velocity_factor);
    // set shell params
    if (!anomaly_of(who))
    {
        velocity.mul(1.25f * m_after_death_velocity_factor);
    }
}

void character_shell_control::TestForWounded(const Fmatrix& xform, IKinematics* CKA)
{
    m_was_wounded = false;
    if (!character_have_wounded_state)
    {
        return;
    }

    CKA->CalculateBones();
    CBoneInstance CBI = CKA->LL_GetBoneInstance(CKA->LL_BoneID("bip01_pelvis"));
    Fmatrix position_matrix;
    position_matrix.mul(xform, CBI.mTransform);

    xrXRC xrc;
    xrc.ray_query(0, Level().ObjectSpace.GetStaticModel(), position_matrix.c, Fvector().set(0.0f, -1.0f, 0.0f),
        pelvis_factor_low_pose_detect);

    if (xrc.r_count())
    {
        m_was_wounded = true;
    }
#ifdef DEBUG
    if (death_anim_debug)
    {
        Msg("death anim: test for wounded %s ", m_was_wounded ? "true" : "false");
    }
#endif
};

void character_shell_control::BodyFalls()
{
    if (m_fell_at < 0.f)
        m_fell_at = Device.fTimeGlobal;
    m_stiff = false;
}

void character_shell_control::Stiffen(CPhysicsShell& shell)
{
    if (m_stiff)
        return;
    const float passed = Device.fTimeGlobal - m_fell_at;
    m_stiff = passed >= skel_ddelay;
    shell.set_JointResistance(m_stiff ? hinge_force_factor1 : hinge_force_factor1 * passed / skel_ddelay);
}
