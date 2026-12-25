#pragma once

#include "xrEngine/Feel_Touch.h"

struct SHit;
class CPhysicsShell;
class character_shell_control
{
public:
    character_shell_control() = default;
    void set_kill_hit(SHit& H) const;
    void set_fatal_impulse(SHit& H) const;
    void apply_start_velocity_factor(IGameObject* who, Fvector& velocity) const;
    void Load(LPCSTR section);
    void TestForWounded(const Fmatrix& xform, IKinematics* CKA);
    // The creature fell: its shell is a new one, limp the first time.
    void BodyFalls();
    // The joints of a dead body stiffen for some seconds. After that there is nothing to do.
    void Stiffen(CPhysicsShell& shell);

private:
    float hinge_force_factor1; // the full resistance of a joint
    float skel_ddelay; // seconds until it is reached
    float m_fell_at{-1.f}; // Device.fTimeGlobal
    bool m_stiff{};
    float skel_fatal_impulse_factor;
    float m_shot_up_factor{};
    float m_after_death_velocity_factor{ 1.0f };

    float pelvis_factor_low_pose_detect;
    BOOL character_have_wounded_state;
    bool m_was_wounded{};
};
