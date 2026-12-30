// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A man in the hands of who kills him with a knife. While he is held nothing of his own moves him: neither the brain nor the
// legs nor the sight. His body stands in the pose of the kill, over whatever motion he was in, and dies out of that pose.
#include "StdAfx.h"

#include "creature/ai/stalker/stalker_held_body.h"
#include "Include/xrRender/Kinematics.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "creature/da_ai_comms.h"
#include "creature/stalker_animation_manager.h"
#include "item/Inventory.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "xrEngine/xr_level_controller.h"

namespace
{
constexpr float taken_in = 0.2f, freed_in = 0.3f; // seconds
}

bool CAI_Stalker::held() const { return m_held && m_held->leaves <= 0.f; }
bool CAI_Stalker::doomed() const { return held() && m_held->grip.doomed; }
float CAI_Stalker::weight_of_hold() const { return m_held ? m_held->weight : 0.f; }

bool CAI_Stalker::can_be_held() const
{
    // Who is proof against a blade is taken as well: he gets up again.
    return g_Alive() && !m_held && !wounded() && !sitting() && !getDestroy() && Visual() && !m_pPhysicsShell;
}

void CAI_Stalker::hold(const Grip& grip)
{
    m_held = std::make_unique<HeldBody>(HeldBody{.grip = grip});
    if (animation_movement_controlled())
        destroy_anim_mov_ctrl();
    CPHMovementControl& legs = *character_physics_support()->movement();
    legs.SetVelocity(Fvector{0.f, 0.f, 0.f});
    // Who holds him stands within his box and would push him away.
    legs.SetNonInteractive(true);
    inventory().Action(kWPN_FIRE, CMD_STOP);
    sound().remove_active_sounds(u32(StalkerSpace::eStalkerSoundMaskAnySound));
    DaAi::Comms::hush(*this);
}

void CAI_Stalker::doom()
{
    if (!held() || std::exchange(m_held->grip.doomed, true))
        return;
    if (m_held->grip.cries && m_death_sound_enabled)
        sound().play(StalkerSpace::eStalkerSoundDie);
}

void CAI_Stalker::finish(SHit& blow)
{
    if (held())
        m_held->grip.dies = true;
    Hit(&blow);
}

bool CAI_Stalker::is_blade_in_him(const SHit& hit) const
{
    return held() && m_held->grip.by == hit.whoID && !m_held->grip.dies;
}

void CAI_Stalker::let_go()
{
    if (!held())
        return;
    character_physics_support()->movement()->SetNonInteractive(false);
    m_held->leaves = freed_in;
}

void CAI_Stalker::lose_hold()
{
    if (held())
        character_physics_support()->movement()->SetNonInteractive(false);
    m_held.reset();
}

void CAI_Stalker::pose_held()
{
    if (!m_held)
        return;
    // The shell has taken the pose and its layers. Death itself comes a frame before it.
    if (m_pPhysicsShell)
    {
        m_held.reset();
        return;
    }
    HeldBody& body = *m_held;
    IKinematics* const skeleton = smart_cast<IKinematics*>(Visual());
    if (held() && !Level().Objects.net_Find(body.grip.by))
        let_go();
    const float time = float(Device.dwTimeGlobal - body.grip.began) * 0.001f;
    if (held())
        body.weight = motion::rises(time, 0.f, taken_in);
    else if ((body.leaves -= client_update_fdelta()) > 0.f)
        body.weight = _min(body.weight, motion::rises(body.leaves, 0.f, freed_in));
    else
    {
        body.posed.Leave(skeleton, character_ik_controller());
        m_held.reset();
        return;
    }

    const BodyMotion& motion = body.grip.kill->man;
    BodyPose pose = motion.Pose(motion.At(time / motion.Seconds()));
    pose.sits = body.grip.low;
    pose.wrists_follow = true;
    if (body.grip.mirrored)
        pose.Mirror();
    body.posed.Show(*skeleton, character_ik_controller(), XFORM(), body.grip.place, pose, body.weight);
}
