#include "StdAfx.h"
#include "player/Actor.h"
#include "base/actor_anim_defs.h"
#include "item/Weapon.h"
#include "item/Inventory.h"
#include "item/Missile.h"
#include "object/Level.h"
#include "Include/xrRender/Kinematics.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrCore/Animation/Motion.hpp"
#include "item/Artefact.h"
#include "item/player_hud.h"
#include "base/actor_defs.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "object/PHMovementControl.h"
#include "item/HudItem.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "player/PdaInHands.h"
#include "player/PlayerMovement.h"
#include "player/step_manager.h"
#include "xrCore/MotionFlags.h"
#include "xrEngine/IGame_Level.h"
#include "base/inventory_space.h"

#include <optional>

namespace
{
// The share of the look that a bone takes.
struct LookTurn
{
    pcstr bone;
    float yaw, pitch, roll;
};
constexpr LookTurn look_turns[] = {
    {"bip01_spine", 0.f, 0.f, 0.3f},
    {"bip01_spine1", 0.4f, 0.2f, 0.3f},
    {"bip01_spine2", 0.4f, 0.7f, 0.2f},
    {"bip01_head", 0.2f, 0.1f, 0.2f},
};
constexpr LookTurn driver_head_turn{"bip01_head", 0.75f, 0.75f, 0.2f};
constexpr size_t head_turn = std::size(look_turns) - 1;

// Seconds in which the legs pass from one gait to another.
constexpr float gait_fade = 0.25f;
// A stop waits for a foot to come down, and the clip of another direction for the body to go there, no longer than this.
constexpr float longest_last_step = 0.25f, longest_turn_aside = 0.15f;

// Null for all but the clips by which a body goes.
const gait::Gait* stride_of(IKinematicsAnimated& model, const MotionID motion)
{
    const gait::Gait* const known = motion ? model.LL_Gait(motion) : nullptr;
    return known && known->kind == gait::Kind::Loop ? known : nullptr;
}

Fvector way_of(const gait::Gait& stride)
{
    Fvector way = stride.velocity;
    way.normalize_safe();
    return way;
}

// Seconds of the clip until a foot comes down; none if none does.
std::optional<float> next_step(const gait::Gait& stride, const float now)
{
    std::optional<float> next;
    for (u32 foot = 0; foot < stride.feet.size(); ++foot)
    {
        const float lands = stride.lands_in(foot, now);
        if (lands >= 0.f && (!next || lands < *next))
            next = lands;
    }
    return next;
}

// A gait begins at the step the one before it is in, and after anything else in the pose nearest to what is shown.
CycleStart stride_start(IKinematicsAnimated& model, const MotionID motion, const u16 part, const gait::Gait& stride,
    const CBlend* shown)
{
    if (const gait::Gait* const before = shown ? stride_of(model, shown->motionID) : nullptr)
    {
        const float phase = before->phase_at(shown->timeCurrent);
        if (phase >= 0.f && stride.phase_at(0.f) >= 0.f)
            return {.seconds = stride.moment_of(phase), .within = gait_fade};
    }

    BoneSet counted;
    if (const gait::Legs* const known = model.LL_Legs())
    {
        for (const gait::Leg& leg : known->legs)
        {
            for (const u16 bone : {leg.thigh, leg.calf, leg.foot, leg.toe})
                counted.set(bone);
        }
    }
    return {.seconds = model.LL_NearestMoment(motion, part, counted, 0.f, stride.seconds), .within = gait_fade};
}
} // namespace

BlendRef PlayMotionByParts(
    IKinematicsAnimated* sa, MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, void* CallbackParam);

void CActor::DeclareLookTurns(const LookTurns turns)
{
    IKinematics* model = smart_cast<IKinematics*>(Visual());
    VERIFY(model);
    if (!model)
        return;

    static_assert(std::size(look_turns) == std::size(decltype(m_look_turns){}));
    m_look_turns_kind = turns;
    for (size_t i = 0; i < std::size(look_turns); ++i)
    {
        model->RemoveLayer(m_look_turns[i]);
        if (turns == LookTurns::Head && i != head_turn)
            continue;
        m_look_turns[i] =
            model->AddLayer({.bone = model->LL_BoneID(look_turns[i].bone), .kind = poses::LayerKind::ModelTurn});
        if (m_look_turns[i])
            continue;

        static u32 hits = 0;
        ++hits;
        if (hits <= 10 || (hits % 500) == 0)
            Msg("! Actor model: no bone '%s', it does not turn with the look (case %u)", look_turns[i].bone, hits);
    }
    RenewLookTurns();
}

void CActor::RenewLookTurns()
{
    IKinematics* model = smart_cast<IKinematics*>(Visual());
    if (!model)
        return;

    Fmatrix turn;
    if (m_look_turns_kind == LookTurns::Head)
    {
        turn.setHPB(angle_normalize_signed(r_torso.yaw - r_model_yaw) * driver_head_turn.yaw,
            -angle_normalize_signed(r_torso.pitch) * driver_head_turn.pitch,
            -angle_normalize_signed(r_torso.roll) * driver_head_turn.roll);
        model->SetLayer(m_look_turns[head_turn], turn);
        return;
    }

    const float yaw = angle_normalize_signed(r_torso.yaw - r_model_yaw - r_model_yaw_delta);
    // The back of who rolls or climbs is bent by the motion alone.
    const float pitch = angle_normalize_signed(r_torso.pitch) *
        (m_movement.Rolls() ? RollMotion::MotionsLeft(m_movement.RollShare()) : IsVaulting() ? m_act.Late() : 1.f);
    const float roll = angle_normalize_signed(r_torso.roll);
    for (size_t i = 0; i < std::size(look_turns); ++i)
    {
        turn.setXYZ(-pitch * look_turns[i].pitch, yaw * look_turns[i].yaw, roll * look_turns[i].roll);
        model->SetLayer(m_look_turns[i], turn);
    }
}

void STorsoWpn::Create(IKinematicsAnimated* K, LPCSTR base0, LPCSTR base1)
{
    char buf[128];
    moving[eIdle] = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_aim_1"));
    moving[eWalk] = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_aim_2"));
    moving[eRun] = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_aim_3"));
    moving[eSprint] = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_escape_0"));
    zoom = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_aim_0"));
    holster = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_holster_0"));
    draw = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_draw_0"));
    reload = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_reload_0"));
    reload_1 = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_reload_1"));
    reload_2 = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_reload_2"));
    drop = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_drop_0"));
    attack = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_attack_1"));
    attack_zoom = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_attack_0"));
    fire_idle = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_attack_1"));
    fire_end = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_attack_2"));
    // Dead Air 1.0 keeps stationary attacks off the legs so crouched meshes stay outside the first-person camera.
    all_attack_0 = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_attack_0"));
    all_attack_1 = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_attack_1"));
    all_attack_2 = K->ID_Cycle_Safe(strconcat(sizeof(buf), buf, base0, "_torso", base1, "_attack_2"));
}
void SAnimState::Create(IKinematicsAnimated* K, LPCSTR base0, LPCSTR base1)
{
    char buf[128];
    legs_fwd = K->ID_Cycle(strconcat(sizeof(buf), buf, base0, base1, "_fwd_0"));
    legs_back = K->ID_Cycle(strconcat(sizeof(buf), buf, base0, base1, "_back_0"));
    legs_ls = K->ID_Cycle(strconcat(sizeof(buf), buf, base0, base1, "_ls_0"));
    legs_rs = K->ID_Cycle(strconcat(sizeof(buf), buf, base0, base1, "_rs_0"));
}

void SActorState::CreateClimb(IKinematicsAnimated* K)
{
    string128 buf, buf1;
    string16 base;

    // climb anims
    xr_strcpy(base, "cl");
    legs_idle = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_idle_1"));
    m_torso_idle = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_torso_0_aim_0"));
    m_walk.Create(K, base, "_run");
    m_run.Create(K, base, "_run");

    // norm anims
    xr_strcpy(base, "norm");
    legs_turn = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_turn"));
    death = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_death_0"));
    m_torso[0].Create(K, base, "_1");
    m_torso[1].Create(K, base, "_2");
    m_torso[2].Create(K, base, "_3");
    m_torso[3].Create(K, base, "_4");
    m_torso[4].Create(K, base, "_5");
    m_torso[5].Create(K, base, "_6");
    m_torso[6].Create(K, base, "_7");
    m_torso[7].Create(K, base, "_8");
    m_torso[8].Create(K, base, "_9");
    m_torso[9].Create(K, base, "_10");
    m_torso[10].Create(K, base, "_11");
    m_torso[11].Create(K, base, "_12");
    m_torso[12].Create(K, base, "_13");

    m_head_idle.invalidate(); /// K->ID_Cycle("head_idle_0");
    jump_begin = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_jump_begin"));
    jump_idle = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_jump_idle"));
    landing[0] = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_jump_end"));
    landing[1] = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_jump_end_1"));

    for (int k = 0; k < 12; ++k)
        m_damage[k] = K->ID_FX(strconcat(sizeof(buf), buf, base, "_damage_", xr_itoa(k, buf1, 10)));
}

void SActorState::Create(IKinematicsAnimated* K, LPCSTR base)
{
    string128 buf, buf1;
    legs_turn = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_turn"));
    legs_idle = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_idle_0"));
    death = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_death_0"));

    m_walk.Create(K, base, "_walk");
    m_run.Create(K, base, "_run");

    m_torso[0].Create(K, base, "_1");
    m_torso[1].Create(K, base, "_2");
    m_torso[2].Create(K, base, "_3");
    m_torso[3].Create(K, base, "_4");
    m_torso[4].Create(K, base, "_5");
    m_torso[5].Create(K, base, "_6");
    m_torso[6].Create(K, base, "_7");
    m_torso[7].Create(K, base, "_8");
    m_torso[8].Create(K, base, "_9");
    m_torso[9].Create(K, base, "_10");
    m_torso[10].Create(K, base, "_11");
    m_torso[11].Create(K, base, "_12");
    m_torso[12].Create(K, base, "_13");

    m_torso_idle = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_torso_0_aim_0"));
    m_head_idle = K->ID_Cycle("head_idle_0");
    jump_begin = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_jump_begin"));
    jump_idle = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_jump_idle"));
    landing[0] = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_jump_end"));
    landing[1] = K->ID_Cycle(strconcat(sizeof(buf), buf, base, "_jump_end_1"));
    kick = K->ID_Cycle_Safe("norm_kick");

    for (int k = 0; k < 12; ++k)
        m_damage[k] = K->ID_FX(strconcat(sizeof(buf), buf, base, "_damage_", xr_itoa(k, buf1, 10)));
}

void SActorSprintState::Create(IKinematicsAnimated* K)
{
    // leg anims
    legs_fwd = K->ID_Cycle("norm_escape_00");
    legs_ls = K->ID_Cycle("norm_escape_ls_00");
    legs_rs = K->ID_Cycle("norm_escape_rs_00");

    legs_jump_fwd = K->ID_Cycle_Safe("norm_escape_jump_00");
    legs_jump_ls = K->ID_Cycle_Safe("norm_escape_ls_jump_00");
    legs_jump_rs = K->ID_Cycle_Safe("norm_escape_rs_jump_00");
}

void SActorMotions::Create(IKinematicsAnimated* V)
{
    m_dead_stop = V->ID_Cycle("norm_dead_stop_0");

    m_normal.Create(V, "norm");
    m_crouch.Create(V, "cr");
    // m_climb.Create	(V,"cr");
    m_climb.CreateClimb(V);
    m_sprint.Create(V);
}

void legs_play_callback(CBlend* blend)
{
    CActor* object = (CActor*)blend->CallbackParam;
    VERIFY(object);
    object->m_current_legs.invalidate();
}

void CActor::g_SetSprintAnimation(u32 mstate_rl, MotionID& head, MotionID& torso, MotionID& legs)
{
    SActorSprintState& sprint = m_anims->m_sprint;

    bool jump = (mstate_rl & mcFall) || (mstate_rl & mcLanding) || (mstate_rl & mcLanding2) || (mstate_rl & mcJump);

    if (mstate_rl & mcFwd)
        legs = (jump && sprint.legs_jump_fwd.valid()) ? sprint.legs_jump_fwd : sprint.legs_fwd;
    else if (mstate_rl & mcLStrafe)
        legs = (jump && sprint.legs_jump_ls.valid()) ? sprint.legs_jump_ls : sprint.legs_ls;
    else if (mstate_rl & mcRStrafe)
        legs = (jump && sprint.legs_jump_rs.valid()) ? sprint.legs_jump_rs : sprint.legs_rs;
}

// Every gait is measured before the first step is made with it.
void CActor::AskGaits(IKinematicsAnimated& model)
{
    if (m_gaits_asked || !model.LL_Legs())
        return;

    m_gaits_asked = true;
    const auto ask = [&](const std::initializer_list<MotionID> motions) {
        for (const MotionID& motion : motions)
        {
            if (motion)
                model.LL_Gait(motion);
        }
    };
    for (const SActorState* const state : {&m_anims->m_normal, &m_anims->m_crouch})
    {
        ask({state->legs_idle, state->legs_turn});
        for (const SAnimState* const gaits : {&state->m_walk, &state->m_run})
            ask({gaits->legs_fwd, gaits->legs_back, gaits->legs_ls, gaits->legs_rs});
    }
    ask({model.ID_Cycle_Safe("cr_idle_1"), m_anims->m_sprint.legs_fwd, m_anims->m_sprint.legs_ls,
        m_anims->m_sprint.legs_rs});
}

// The clip the legs are to show now: a wish to stop waits for the step that is being made, a wish to go another way for the
// body to go there. The body itself waits for nothing.
MotionID CActor::LegsInStep(IKinematicsAnimated& model, const MotionID wish, const u32 state)
{
    const auto at_once = [&] {
        m_legs_wait = {};
        return wish;
    };
    if (wish == m_current_legs || !m_current_legs || !m_current_legs_blend ||
        m_current_legs_blend->motionID != m_current_legs || (state ^ m_legs_state) & (mcCrouch | mcClimb))
        return at_once();

    const gait::Gait* const goes = stride_of(model, m_current_legs);
    if (!goes)
        return at_once();

    const gait::Gait* const turned = state & mcAnyMove ? stride_of(model, wish) : nullptr;
    if (m_legs_wait.wish != wish)
    {
        float wait = 0.f;
        if (!(state & mcAnyMove))
        {
            const float rate = m_current_legs_blend->speed;
            const auto lands = next_step(*goes, m_current_legs_blend->timeCurrent);
            if (lands && rate > EPS_L && *lands <= longest_last_step * rate)
                wait = *lands / rate;
        }
        else if (turned && way_of(*goes).dotproduct(way_of(*turned)) < 0.7f)
            wait = longest_turn_aside;
        m_legs_wait = {wish, Device.fTimeGlobal + wait};
    }
    if (Device.fTimeGlobal >= m_legs_wait.until)
        return at_once();

    if (turned)
    {
        const Fvector& velocity = character_physics_support()->movement()->GetVelocity();
        const Fmatrix& stands = XFORM();
        const Fvector body{velocity.dotproduct(stands.i), velocity.dotproduct(stands.j), velocity.dotproduct(stands.k)};
        if (body.dotproduct(way_of(*turned)) > body.dotproduct(way_of(*goes)))
            return at_once();
    }
    return m_current_legs;
}

void CActor::g_SetAnimation(u32 mstate_rl)
{
    if (!g_Alive())
    {
        if (m_current_legs || m_current_torso)
        {
            m_current_legs.invalidate();
            m_current_torso.invalidate();
        }

        return;
    }
    const u32 mstate_old = m_movement.LastBits();
    STorsoWpn::eMovingState moving_idx = STorsoWpn::eIdle;
    SActorState* ST = nullptr;
    SAnimState* AS = nullptr;

    if (mstate_rl & mcCrouch)
        ST = &m_anims->m_crouch;
    else if (mstate_rl & mcClimb)
        ST = &m_anims->m_climb;
    else
        ST = &m_anims->m_normal;

    bool bAccelerated = isActorAccelerated(mstate_rl, IsZoomAimingMode());
    if (bAccelerated)
    {
        AS = &ST->m_run;
    }
    else
    {
        AS = &ST->m_walk;
    }
    if (mstate_rl & mcAnyMove)
    {
        if (bAccelerated)
            moving_idx = STorsoWpn::eRun;
        else
            moving_idx = STorsoWpn::eWalk;
    }
    // анимации
    MotionID M_legs;
    MotionID M_torso;
    MotionID M_head;

    //если мы просто стоим на месте
    bool is_standing = false;
    const bool playKick = Kicks() && ST->kick.valid();

    // Legs
    if (mstate_rl & mcLanding)
        M_legs = ST->landing[0];
    else if (mstate_rl & mcLanding2)
        M_legs = ST->landing[1];
    else if ((mstate_rl & mcTurn) && !(mstate_rl & mcClimb))
        M_legs = ST->legs_turn;
    else if (mstate_rl & mcFall)
        M_legs = ST->jump_idle;
    else if (mstate_rl & mcJump)
        M_legs = ST->jump_begin;
    else if (playKick)
        M_legs = ST->kick;
    else if (mstate_rl & mcFwd)
        M_legs = AS->legs_fwd;
    else if (mstate_rl & mcBack)
        M_legs = AS->legs_back;
    else if (mstate_rl & mcLStrafe)
        M_legs = AS->legs_ls;
    else if (mstate_rl & mcRStrafe)
        M_legs = AS->legs_rs;
    else
        is_standing = true;

    if ((mstate_rl & mcSprint) && !playKick)
    {
        g_SetSprintAnimation(mstate_rl, M_head, M_torso, M_legs);
        moving_idx = STorsoWpn::eSprint;
    }

    if (this == Level().CurrentViewEntity())
    {
        if ((mstate_rl & mcSprint) != (mstate_old & mcSprint))
        {
            g_player_hud->OnMovementChanged(mcSprint);
        }
        // crouching or walking while on the move picks the cycle again too (moving / moving crouch)
        else if ((mstate_rl & mcAnyMove) != (mstate_old & mcAnyMove) ||
            ((mstate_rl & mcAnyMove) && ((mstate_rl ^ mstate_old) & (mcCrouch | mcAccel))))
        {
            g_player_hud->OnMovementChanged(mcAnyMove);
        }
    };

    //-----------------------------------------------------------------------
    // Torso
    if (mstate_rl & mcClimb)
    {
        if (mstate_rl & mcFwd)
            M_torso = AS->legs_fwd;
        else if (mstate_rl & mcBack)
            M_torso = AS->legs_back;
        else if (mstate_rl & mcLStrafe)
            M_torso = AS->legs_ls;
        else if (mstate_rl & mcRStrafe)
            M_torso = AS->legs_rs;
    }

    if (!M_torso)
    {
        CInventoryItem* _i = inventory().ActiveItem();
        CHudItem* H = smart_cast<CHudItem*>(_i);
        CWeapon* W = smart_cast<CWeapon*>(_i);
        CMissile* M = smart_cast<CMissile*>(_i);
        CArtefact* A = smart_cast<CArtefact*>(_i);

        if (H)
        {
            VERIFY(H->animation_slot() <= _total_anim_slots_);
            STorsoWpn* TW = &ST->m_torso[H->animation_slot() - 1];
            if (!b_DropActivated && !fis_zero(f_DropPower))
            {
                M_torso = TW->drop;
                if (!M_torso)
                {
                    Msg("! drop animation for %s", H->object().cName().c_str());
                    M_torso = ST->m_torso_idle;
                };
                m_bAnimTorsoPlayed = TRUE;
            }
            else
            {
                if (!m_bAnimTorsoPlayed)
                {
                    if (W)
                    {
                        bool K = inventory().GetActiveSlot() == KNIFE_SLOT;
                        bool R3 = W->IsTriStateReload();

                        if (K)
                        {
                            switch (W->GetState())
                            {
                            case CWeapon::eIdle: M_torso = TW->moving[moving_idx]; break;

                            case CWeapon::eFire:
                                if (is_standing)
                                    M_torso = M_legs = M_head = TW->all_attack_0;
                                else
                                    M_torso = TW->attack_zoom;
                                break;

                            case CWeapon::eFire2:
                                if (is_standing)
                                    M_torso = M_legs = M_head = TW->all_attack_1;
                                else
                                    M_torso = TW->fire_idle;
                                break;

                            case CWeapon::eReload: M_torso = TW->reload; break;
                            case CWeapon::eShowing: M_torso = TW->draw; break;
                            case CWeapon::eHiding: M_torso = TW->holster; break;
                            default: M_torso = TW->moving[moving_idx]; break;
                            }
                        }
                        else
                        {
                            switch (W->GetState())
                            {
                            case CWeapon::eIdle: M_torso = W->IsZoomed() ? TW->zoom : TW->moving[moving_idx]; break;
                            case CWeapon::eFire: M_torso = W->IsZoomed() ? TW->attack_zoom : TW->attack; break;
                            case CWeapon::eFire2: M_torso = W->IsZoomed() ? TW->attack_zoom : TW->attack; break;
                            case CWeapon::eReload:
                                if (!R3)
                                    M_torso = TW->reload;
                                else
                                {
                                    CWeapon::EWeaponSubStates sub_st = W->GetReloadState();
                                    switch (sub_st)
                                    {
                                    case CWeapon::eSubstateReloadBegin: M_torso = TW->reload; break;
                                    case CWeapon::eSubstateReloadInProcess: M_torso = TW->reload_1; break;
                                    case CWeapon::eSubstateReloadEnd: M_torso = TW->reload_2; break;
                                    default: M_torso = TW->reload; break;
                                    }
                                }
                                break;

                            case CWeapon::eShowing: M_torso = TW->draw; break;
                            case CWeapon::eHiding: M_torso = TW->holster; break;
                            default: M_torso = TW->moving[moving_idx]; break;
                            }
                        }
                    }
                    else if (M)
                    {
                        if (is_standing)
                        {
                            switch (M->GetState())
                            {
                            case CMissile::eShowing: M_torso = TW->draw; break;
                            case CMissile::eHiding: M_torso = TW->holster; break;
                            case CMissile::eIdle: M_torso = TW->moving[moving_idx]; break;
                            case CMissile::eThrowStart: M_torso = M_legs = M_head = TW->all_attack_0; break;
                            case CMissile::eReady: M_torso = M_legs = M_head = TW->all_attack_1; break;
                            case CMissile::eThrow: M_torso = M_legs = M_head = TW->all_attack_2; break;
                            case CMissile::eThrowEnd: M_torso = M_legs = M_head = TW->all_attack_2; break;
                            default: M_torso = TW->draw; break;
                            }
                        }
                        else
                        {
                            switch (M->GetState())
                            {
                            case CMissile::eShowing: M_torso = TW->draw; break;
                            case CMissile::eHiding: M_torso = TW->holster; break;
                            case CMissile::eIdle: M_torso = TW->moving[moving_idx]; break;
                            case CMissile::eThrowStart: M_torso = TW->attack_zoom; break;
                            case CMissile::eReady: M_torso = TW->fire_idle; break;
                            case CMissile::eThrow: M_torso = TW->fire_end; break;
                            case CMissile::eThrowEnd: M_torso = TW->fire_end; break;
                            default: M_torso = TW->draw; break;
                            }
                        }
                    }
                    else if (A)
                    {
                        switch (A->GetState())
                        {
                        case CArtefact::eIdle: M_torso = TW->moving[moving_idx]; break;
                        case CArtefact::eShowing: M_torso = TW->draw; break;
                        case CArtefact::eHiding: M_torso = TW->holster; break;
                        case CArtefact::eActivating: M_torso = TW->zoom; break;
                        default: M_torso = TW->moving[moving_idx];
                        }
                    }
                }
            }
        }
        else if (m_pda.IsShown())
        {
            const STorsoWpn& with_pda = ST->m_torso[12];
            switch (m_pda.stage())
            {
            case PdaInHands::Stage::Rises: M_torso = with_pda.draw; break;
            case PdaInHands::Stage::Goes: M_torso = with_pda.holster; break;
            default: M_torso = m_pda.IsRaised() ? with_pda.zoom : with_pda.moving[moving_idx]; break;
            }
        }
        else
        {
            // Keep movement-specific torso animation when the actor has no active HUD item.
            M_torso = ST->m_torso[4].moving[moving_idx];
        }
    }

    // XXX: check why 'mid' was unused
    //MotionID mid = smart_cast<IKinematicsAnimated*>(Visual())->ID_Cycle("norm_idle_0");

    if (!M_legs)
    {
        if ((mstate_rl & mcCrouch) && !isActorAccelerated(mstate_rl, IsZoomAimingMode())) //!(mstate_rl&mcAccel))
        {
            M_legs = smart_cast<IKinematicsAnimated*>(Visual())->ID_Cycle("cr_idle_1");
        }
        else
            M_legs = ST->legs_idle;
    }
    if (!M_head)
        M_head = ST->m_head_idle;

    if (!M_torso)
    {
        if (m_bAnimTorsoPlayed)
            M_torso = m_current_torso;
        else
            M_torso = ST->m_torso_idle;
    }

    IKinematicsAnimated* const model = smart_cast<IKinematicsAnimated*>(Visual());
    AskGaits(*model);

    // An attack of the whole body is one clip for the legs and the torso, and so is a ladder.
    constexpr u32 off_the_ground = mcLanding | mcLanding2 | mcFall | mcJump | mcClimb;
    const bool on_feet = !(mstate_rl & off_the_ground) && !playKick && M_legs != M_torso;
    const MotionID wished_legs = M_legs;
    if (on_feet)
        M_legs = LegsInStep(*model, M_legs, mstate_rl);
    else
        m_legs_wait = {};

    CMotionDef* const legs_def = model->LL_GetMotionDef(M_legs);
    const gait::Gait* const stride =
        on_feet && legs_def && legs_def->bone_or_part != BI_NONE ? model->LL_Gait(M_legs) : nullptr;
    const CBlend* const shown_legs =
        m_current_legs && m_current_legs_blend && m_current_legs_blend->motionID == m_current_legs ?
        m_current_legs_blend.get() : nullptr;
    std::optional<CycleStart> legs_start;
    if (m_current_legs != M_legs && stride && (stride->kind == gait::Kind::Loop || stride->kind == gait::Kind::Idle))
        legs_start = stride_start(*model, M_legs, legs_def->bone_or_part, *stride, shown_legs);

    // The torso keeps to the legs where both files say so, from the very moment either of them changes. Only when the legs
    // still make the last step of a walk the torso stands already.
    CMotionDef* const torso_def = M_torso ? model->LL_GetMotionDef(M_torso) : nullptr;
    const bool last_step = M_legs != wished_legs && !(mstate_rl & mcAnyMove);
    const bool in_step = !last_step && torso_def && legs_def && torso_def->flags & legs_def->flags & esmSyncPart;
    std::optional<CycleStart> torso_start;
    if (in_step && torso_def->bone_or_part != BI_NONE && !torso_def->StopAtEnd())
    {
        const float turn = float(model->LL_MotionFrames(M_torso)) * SAMPLE_SPF;
        if (const float legs_turn = float(model->LL_MotionFrames(M_legs)) * SAMPLE_SPF; legs_start && !fis_zero(legs_turn))
            torso_start = CycleStart{.seconds = legs_start->seconds / legs_turn * turn, .within = legs_start->within};
        else if (m_current_legs == M_legs && shown_legs && !fis_zero(shown_legs->timeTotal))
            torso_start = CycleStart{.seconds = shown_legs->timeCurrent / shown_legs->timeTotal * turn};
    }

    // есть анимация для всего - запустим / иначе запустим анимацию по частям
    if (m_current_torso != M_torso || (torso_start && legs_start))
    {
        const PlayCallback ended = m_bAnimTorsoPlayed ? AnimTorsoPlayCallBack : nullptr;
        if (torso_start)
            m_current_torso_blend = model->PlayCycle(torso_def->bone_or_part, M_torso, *torso_start, ended, this);
        else
            m_current_torso_blend = model->PlayCycle(M_torso, TRUE, ended, this);

        m_current_torso = M_torso;
    }

    if (m_current_head != M_head)
    {
        if (M_head)
            model->PlayCycle(M_head);

        m_current_head = M_head;
    }

    // Remember where the walk cycle stands while the actor really moves. A change of direction
    // takes the actual velocity through zero, and g_cl_CheckControls drops mcAnyMove for the frame
    // or two it stays under 0.2 m/s, so without this the legs come back on the stock "just started
    // moving" path and restart from the middle of a stride - which reads as the legs teleporting
    // into the new animation. Only for clips whose steps are not known.
    if ((mstate_rl & mcAnyMove) && (mstate_old & mcAnyMove) && m_current_legs_blend && m_current_legs.valid() &&
        m_current_legs_blend->motionID == m_current_legs && !fis_zero(m_current_legs_blend->timeTotal))
    {
        m_legs_cycle_phase =
            fmod(m_current_legs_blend->timeCurrent, m_current_legs_blend->timeTotal) / m_current_legs_blend->timeTotal;
        m_legs_cycle_phase_time = Device.dwTimeGlobal;
    }

    if (m_current_legs != M_legs)
    {
        float pos = 0.f;
        VERIFY(!m_current_legs_blend || !fis_zero(m_current_legs_blend->timeTotal));
        if ((mstate_rl & mcAnyMove) && (mstate_old & mcAnyMove) && m_current_legs_blend)
            pos = fmod(m_current_legs_blend->timeCurrent, m_current_legs_blend->timeTotal) /
                m_current_legs_blend->timeTotal;

        if (legs_start)
            m_current_legs_blend =
                model->PlayCycle(legs_def->bone_or_part, M_legs, *legs_start, legs_play_callback, this);
        else
            m_current_legs_blend = PlayMotionByParts(model, M_legs, TRUE, legs_play_callback, this);

        if ((!(mstate_old & mcAnyMove)) && (mstate_rl & mcAnyMove))
        {
            // Half a cycle is the stock guess for a standing start. A stride that was interrupted
            // moments ago is not a standing start, so it picks up where it left off instead.
            static float resync_time =
                READ_IF_EXISTS(pSettings, r_float, "actor_animation", "legs_cycle_resync_time", 0.25f);
            const u32 gap = Device.dwTimeGlobal - m_legs_cycle_phase_time;
            const bool stride_still_warm = m_legs_cycle_phase_time && gap <= u32(resync_time * 1000.f);
            pos = stride_still_warm ? m_legs_cycle_phase : 0.5f; // 0.5f*Random.randI(2);
        }
        if (m_current_legs_blend && !legs_start)
            m_current_legs_blend->timeCurrent = m_current_legs_blend->timeTotal * pos;

        m_current_legs = M_legs;
        m_legs_state = mstate_rl;

        CStepManager::on_animation_start(M_legs, m_current_legs_blend);
    }

    if (m_current_legs_blend && stride && stride->kind == gait::Kind::Loop)
        gait::keep_pace(*m_current_legs_blend, *stride, legs_def->Speed(),
            character_physics_support()->movement()->GetFlatVelocityActual(), Device.fTimeDelta);

    if (!m_current_torso_blend || !torso_def)
        return;

    if (in_step && m_current_legs_blend && !fis_zero(m_current_legs_blend->timeTotal))
    {
        const float longer = m_current_torso_blend->timeTotal / m_current_legs_blend->timeTotal;
        m_current_torso_blend->timeCurrent = m_current_legs_blend->timeCurrent * longer;
        m_current_torso_blend->speed = m_current_legs_blend->speed * longer;
        m_torso_in_step = true;
    }
    else if (m_torso_in_step)
    {
        m_current_torso_blend->speed = torso_def->Speed();
        m_torso_in_step = false;
    }
}
