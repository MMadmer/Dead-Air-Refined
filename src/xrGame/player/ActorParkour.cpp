// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The parkour of the player: when an obstacle is looked for, and how a motion carries the body, the view, the hands and what
// is heard of it.
#include "StdAfx.h"

#include "player/Actor.h"
#include "Common/math/Damp.h"
#include "Include/xrRender/Kinematics.h"
#include "item/Inventory.h"
#include "item/player_hud.h"
#include "level/Actor_Flags.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "object/surface_fx.h"
#include "object/surface_trace.h"
#include "player/ActorCondition.h"
#include "player/CameraClearance.h"
#include "player/CharacterBoxes.h"
#include "player/ParkourAct.h"
#include "player/PlayerData.h"
#include "player/PosedBody.h"
#include "xrEngine/CameraBase.h"
#include "xrPhysics/IElevatorState.h"

extern float g_hud_mirror;
int g_parkour_dbg = 0;

namespace
{
constexpr float gravity = 9.81f;

// configs\engine\parkour.ltx
struct ParkourSlideData
{
    float steady_after, fastest, cloth;

    void Read(const Tuning::Section& in)
    {
        in(steady_after, "steady_after");
        in(fastest, "fastest");
        in(cloth, "cloth");
    }
};
const Tuning::Table<ParkourSlideData> g_parkour_slide{"engine_parkour_slide"};

struct ParkourViewData
{
    float settles_in, back_in, ahead_in;
    Fvector2 kill_frees_look;
    float steepest, neck_behind, neck_aside;

    void Read(const Tuning::Section& in)
    {
        in(settles_in, "settles_in");
        in(back_in, "back_in");
        in(ahead_in, "ahead_in");
        in(kill_frees_look, "kill_frees_look");
        in(steepest, "steepest", 0.f, 89.f);
        in(neck_behind, "neck_behind");
        in(neck_aside, "neck_aside", 0.f);
    }
};
const Tuning::Table<ParkourViewData> g_parkour_view{"engine_parkour_view"};

using ParkourTakes = xr_vector<shared_str>;
struct ParkourSoundsData
{
    ParkourTakes palm, cloth, effort_soft, effort_medium, effort_hard, breath, slide;

    void Read(const Tuning::Section& in)
    {
        in(palm, "palm");
        in(cloth, "cloth");
        in(effort_soft, "effort_soft");
        in(effort_medium, "effort_medium");
        in(effort_hard, "effort_hard");
        in(breath, "breath");
        in(slide, "slide");
    }
};
const Tuning::Table<ParkourSoundsData> g_parkour_sounds{"engine_parkour_sounds"};

class RoomOfBody final : public ObstacleRoom
{
public:
    explicit RoomOfBody(const CameraClearance& around) : m_around(around) {}

    ObstacleFace Look(const BoxSweep::Box& box, const Fvector& way) const override
    {
        const CameraClearance::Met met = m_around.look(box, way);
        return {met.share, met.normal, met.bears};
    }
    bool IsFree(const BoxSweep::Box& box) const override { return m_around.is_free(box); }

private:
    const CameraClearance& m_around;
};

// Before the feet: so far aside, from so low to so high and so far ahead.
Fbox before(const BodyFrame& feet, float aside, float low, float high, float ahead)
{
    Fbox region;
    region.invalidate();
    const Fmatrix frame = feet.matrix();
    for (const float x : {-aside, aside})
        for (const float y : {low, high})
            for (const float z : {-0.4f, ahead})
            {
                Fvector corner;
                frame.transform_tiny(corner, Fvector{x, y, z});
                region.modify(corner);
            }
    return region;
}

// By ParkourMove::Sign; the feet are heard by what they step on.
constexpr ParkourTakes ParkourSoundsData::* voices[]{nullptr, nullptr, &ParkourSoundsData::palm, &ParkourSoundsData::palm,
    &ParkourSoundsData::cloth, &ParkourSoundsData::effort_soft, &ParkourSoundsData::effort_medium,
    &ParkourSoundsData::effort_hard, &ParkourSoundsData::breath};
static_assert(std::size(voices) == size_t(ParkourMove::Sign::Count));

void play(ref_sound& sound, const ParkourTakes& takes, IGameObject* owner, float volume)
{
    if (takes.empty())
        return;
    sound.create(::Random.pick(takes).c_str(), st_Effect, sg_SourceType);
    if (!sound._handle())
        return;
    sound.play(owner, sm_2D);
    sound.set_volume(volume);
}

// The view goes down by `down` more, and banks about its own way.
void turn_view(CameraPose& view, float down, float bank)
{
    Fmatrix turn;
    turn.rotation(Fvector{1.f, 0.f, 0.f}, down);
    view.step(turn);
    turn.rotation(Fvector{0.f, 0.f, 1.f}, -bank);
    view.step(turn);
}
} // namespace

bool CActor::ActAllowsCommand(int cmd) const
{
    // He may already say what he does next.
    switch (cmd)
    {
    case kFWD:
    case kBACK:
    case kL_STRAFE:
    case kR_STRAFE:
    case kMOVE_AROUND:
    case kJUMP:
    case kACCEL:
    case kSPRINT_TOGGLE: return true;
    default: return FallRollAllowsCommand(cmd);
    }
}

bool CActor::HasObstacleAhead()
{
    if (!m_parkour || m_act.GoesOn() || !m_movement.MayClimb() || m_movement.Mode() != MoveMode::Ground)
        return false;
    const auto choice = LookForObstacle(false, m_parkour.lowest, false);
    return choice && choice->after <= 0.f && choice->move->hands.size();
}

float CActor::StaminaToSpend() const { return GodMode() ? 1.f : conditions().GetPower(); }
float CActor::CostOfOutfit() { return conditions().HitPowerEffect(1.f); }

std::optional<Parkour::Choice> CActor::LookForObstacle(bool by_itself, float lowest, bool logs)
{
    const CPHMovementControl& control = *character_physics_support()->movement();
    // A motion goes from a place of the world: whoever is carried would be left behind.
    if (control.SupportVelocity().magnitude() > g_parkour->bears_still)
        return {};
    const BodyFrame feet = WalkFrame();
    const Parkour::Asker asker{
        .speed = _max(control.Frame().flat(control.GetVelocity()).dotproduct(feet.forward), 0.f),
        .weight = inventory().TotalWeight() / _max(MaxCarryWeight(), 1.f),
        .stamina = StaminaToSpend(),
        .costs = CostOfOutfit(),
        .by_itself = by_itself,
    };
    ObstacleSearch search;
    search.reach = m_parkour.Reach(asker.speed, by_itself);
    search.lowest = lowest;
    search.highest = by_itself ? m_parkour.StepTo() : m_parkour.highest;
    search.drop = m_parkour.down_most;
    search.behind = m_parkour.behind;

    const RoomOfBody room(*m_around_body);
    if (by_itself)
    {
        // Mostly there is nothing, and little is asked to know that.
        m_around_body->gather_for_body(before(feet, 0.25f, lowest - 0.15f, lowest, search.reach + 0.1f), this);
        if (!search.IsMet(feet, room))
            return {};
    }
    constexpr float over_the_top = 2.1f, and_more = 0.4f;
    const float ahead = search.reach + search.deepest + search.behind + and_more;
    m_around_body->gather_for_body(
        before(feet, 0.6f + ahead * 0.3f, -search.drop - 0.1f, search.highest + over_the_top, ahead), this);
    const std::optional<Obstacle> obstacle = search.Find(feet, room);
    std::optional<Parkour::Choice> choice = obstacle ? m_parkour.Choose(*obstacle, asker) : std::nullopt;
    if (g_parkour_dbg && logs)
    {
        if (!obstacle)
            Msg("~ [parkour] %s, at %.1f m/s", search.miss, asker.speed);
        else
            Msg("~ [parkour] %s%s: %.2f high in %.2f m, %s%.2f deep, on it %s for %.2f, behind it %s for %.1f, %.2f over it, at %.1f m/s, stamina %.2f",
                choice ? choice->move->name.c_str() : "nothing fits", choice && choice->after > 0.f ? " soon" : "", obstacle->top,
                obstacle->distance, obstacle->ends ? "" : "over ", obstacle->depth, obstacle->on_top ? "room" : "no room",
                obstacle->holds, obstacle->spots ? "room" : "no room",
                obstacle->spots ? Obstacle::first_spot + Obstacle::next_spot * float(obstacle->spots - 1) : 0.f,
                obstacle->headroom, asker.speed, asker.stamina);
    }
    return choice;
}

bool CActor::BeginParkour(const Parkour::Choice& choice, const MoveSense& sense)
{
    const bool has_hands = choice.move->hands.size();
    BodyFrame from = WalkFrame();
    from.forward = choice.way;
    const Fmatrix frame = from.matrix();
    Fvector there;
    frame.transform_tiny(there, choice.move->motion.Feet(1.f, choice.place));
    if (!HasRoomFor(choice.ends, there, frame) || !m_movement.AskClimb(!has_hands))
        return false;
    if (IElevatorState* const ladder = character_physics_support()->movement()->ElevatorState())
        ladder->LetGo();
    LeaveAct();

    m_act.kind = ParkourAct::Kind::Obstacle;
    m_act.time = 0.f;
    m_act.began = Device.dwTimeGlobal;
    m_act.room = Position();
    m_act.looks_in = g_parkour->looks_at_way_every;
    m_act.move = choice.move;
    m_act.kill = nullptr;
    m_act.comes_in = g_parkour->begins_in;
    m_act.place = choice.place;
    m_act.seconds = choice.seconds;
    m_act.ends = choice.ends;
    m_act.heard = 0;
    m_act.from = frame;
    m_act.came_with = MovingState() & mcSprint ?
        character_physics_support()->movement()->GetVelocity().dotproduct(frame.k) :
        0.f;
    m_act.off = Fvector{}.sub(choice.move->motion.Feet(m_act.Share(), m_act.place));

    BodyPose begins = choice.move->motion.At(m_act.Share(), m_act.place);
    if (g_hud_mirror < 0.f)
        begins.Mirror();
    m_act.from.transform_tiny(there, begins.eye.place + m_act.off);
    m_act.eye_off.sub(cam_FirstEye()->pose.position, there);
    m_act.eye_left = g_parkour_view->settles_in;

    m_movement.SpendJumpKey();
    if (!GodMode())
        conditions().PowerHit(choice.stamina, true);
    if (has_hands)
    {
        m_parkour_hands.take({.owner = hands::Owner::Parkour, .left_item = true, .at_once = true});
        if (g_player_hud)
            g_player_hud->body_play(m_parkour.hands.c_str(), choice.move->hands.c_str(), choice.seconds,
                m_act.place.entered * choice.seconds);
    }
    AnswerMovement(m_movement.Follow(sense));
    return true;
}

void CActor::HearAct()
{
    const xr_vector<ParkourMove::Event>& events = m_act.move->events;
    for (const float share = m_act.Share(); m_act.heard < events.size() && events[m_act.heard].share <= share; ++m_act.heard)
    {
        const ParkourMove::Event& event = events[m_act.heard];
        if (event.share < m_act.place.entered)
            continue;
        if (const auto voice = voices[u32(event.sign)])
        {
            play(m_parkour_sounds[u32(event.sign)], (*g_parkour_sounds).*voice, this, event.power);
            continue;
        }
        const bool mirrored = g_hud_mirror < 0.f;
        BodyPose pose = m_act.move->motion.At(event.share, m_act.place);
        if (mirrored)
            pose.Mirror();
        const bool right = (event.sign == ParkourMove::Sign::RightFoot) != mirrored;
        Fvector foot;
        m_act.from.transform_tiny(foot, pose.feet[right ? BodyPose::Right : BodyPose::Left].place);
        StepAt(foot, event.power, HUDview());
    }
}

bool CActor::HasRoomFor(Stance stance, const Fvector& feet, const Fmatrix& frame, const IGameObject* partner)
{
    const BodyFrame there{.position = feet, .up = frame.j, .forward = frame.k};
    m_around_body->gather_for_body(before(there, 0.3f, 0.f, 2.f, 0.4f), this, partner);
    return ObstacleSearch::HasRoom(there, stance, RoomOfBody(*m_around_body));
}

// The level is where it was as he began; a door, a creature or a car may have come into the way since.
bool CActor::IsActBarred(float dt)
{
    const bool over = m_act.Share() >= 1.f;
    if ((m_act.looks_in -= dt) > 0.f && !over)
        return false;
    m_act.looks_in = g_parkour->looks_at_way_every;
    if (HasRoomFor(Stance::Low, Position(), m_act.from))
        m_act.room = Position();
    Fvector there;
    m_act.from.transform_tiny(there, m_act.move->motion.Feet(1.f, m_act.place));
    return !HasRoomFor(m_act.ends, there, m_act.from);
}

// Out of the motion and onto his feet, or into a fall from there.
void CActor::SetDown(const Fvector& feet, Stance stance)
{
    Position().set(feet);
    LeaveAct();
    m_movement.EndClimb();
    AnswerMovement(m_movement.Follow(SenseMovement()));
    if (stance > m_movement.Posture())
    {
        m_movement.GetLower(stance);
        CharacterBoxes(*character_physics_support()->movement()).Put(stance);
    }
    ForceTransform(Fmatrix{XFORM()});
}

void CActor::EndParkour(u32 wish)
{
    const ParkourAct act = m_act;
    CPHMovementControl& control = *character_physics_support()->movement();
    Fvector there;
    act.from.transform_tiny(there, act.move->motion.Feet(1.f, act.place));
    SetDown(there, act.ends);

    Fvector velocity{0.f, 0.f, 0.f};
    if (wish & mcFwd)
        velocity.mul(act.from.k,
            _max(act.move->motion.LeavesAt() * act.move->motion.Seconds() / act.seconds, act.came_with * g_parkour->momentum));
    // The rest of a deep way down.
    if (act.move->motion.GoesOver() && act.place.beyond <= ObstacleMotion::DownTo(-flt_max, act.place.top))
        velocity.mad(act.from.j, -g_parkour->falls_on_at);
    control.SetVelocity(velocity);
}

// The body, the view and the hands are his own again, by and by.
void CActor::LeaveAct()
{
    // What he does next is not the jump he was about to do either.
    m_parkour_waits = 0.f;
    if (!m_act.GoesOn())
        return;
    LetPreyGo();
    if (const std::optional<ActPose> act = PoseOfAct())
    {
        // Told from his feet it goes along with him while it fades.
        Fmatrix feet = act->frame;
        feet.c = Position();
        const Fmatrix to_feet = Fmatrix().mul_43(Fmatrix().invert(feet), act->frame);
        m_act.last = act->pose;
        m_act.last.Move(to_feet.c);
        m_act.from = feet;
        Fvector eye;
        feet.transform_tiny(eye, m_act.last.eye.place);
        m_act.eye_off.sub(eye, Position());
        CurrentHeight = m_act.eye_off.y;
        m_act.eye_off.y = 0.f;
        m_act.eye_left = g_parkour_view->settles_in;
        m_act.left = g_parkour->leaves_in;
    }
    if (m_act.HasHands())
    {
        if (g_player_hud)
            g_player_hud->body_stop();
        m_parkour_hands.give_back();
    }
    if (m_act.kind == ParkourAct::Kind::Slide)
        m_slide_sound.stop_deferred();
    m_act.kind = ParkourAct::Kind::None;
}

// At once: the body is not his any more, or is somewhere else.
void CActor::DropAct()
{
    LeaveAct();
    m_act.left = m_act.eye_left = 0.f;
    m_posed_body.Leave(smart_cast<IKinematics*>(Visual()), character_ik_controller());
}

void CActor::StopAct()
{
    if (!m_act.GoesOn())
        return;
    DropAct();
    m_movement.EndClimb();
    m_movement.EndSlide();
}

bool CActor::MaySlide()
{
    const Parkour::Slide& slide = m_parkour.Sliding();
    if (!m_parkour || !slide || m_movement.Mode() != MoveMode::Ground || m_movement.Posture() != Stance::Upright ||
        !(MovingState() & mcSprint))
        return false;
    const CPHMovementControl& control = *character_physics_support()->movement();
    const float stamina = slide.stamina + slide.stamina_by_weight * inventory().TotalWeight() / _max(MaxCarryWeight(), 1.f);
    return control.Frame().flat(control.GetVelocity()).magnitude() >= slide.from && StaminaToSpend() >= stamina * CostOfOutfit();
}

bool CActor::BeginSlide(u32 wish, const MoveSense& sense)
{
    if (!(wish & mcCrouch) || m_movement.CrouchSpent() || sense.aims || sense.wades || !MaySlide() || !m_movement.AskSlide())
        return false;
    const Parkour::Slide& slide = m_parkour.Sliding();
    const CPHMovementControl& control = *character_physics_support()->movement();
    Fvector way = control.Frame().flat(control.GetVelocity());
    const float speed = way.magnitude();
    const float stamina = slide.stamina + slide.stamina_by_weight * inventory().TotalWeight() / _max(MaxCarryWeight(), 1.f);

    LeaveAct();
    m_act.kind = ParkourAct::Kind::Slide;
    m_act.time = 0.f;
    m_act.move = nullptr;
    m_act.kill = nullptr;
    m_act.comes_in = g_parkour->begins_in;
    m_act.off = {};
    m_act.speed = speed * slide.push;
    BodyFrame from = WalkFrame();
    from.forward.div(way, speed);
    m_act.from = from.matrix();
    const Fvector& eye = cam_FirstEye()->pose.position;
    BodyPose begins = slide.motion.Pose(slide.motion.At(0.f));
    if (g_hud_mirror < 0.f)
        begins.Mirror();
    Fvector there;
    m_act.from.transform_tiny(there, begins.eye.place);
    m_act.eye_off.sub(eye, there);
    m_act.eye_left = g_parkour_view->settles_in;
    // The key of a crouch that is switched on has begun the slide and nothing more.
    if (m_movement.CrouchStays())
        m_movement.HoldCrouch();
    if (!GodMode())
        conditions().PowerHit(stamina, true);
    play(m_slide_sound, g_parkour_sounds->slide, this, 1.f);
    play(m_parkour_sounds[u32(ParkourMove::Sign::Cloth)], g_parkour_sounds->cloth, this, g_parkour_slide->cloth);
    AnswerMovement(m_movement.Follow(sense));
    return true;
}

// The jump key ends it too, and that is for the movement to say.
void CActor::GoOnSliding(const MoveSense& sense, float dt)
{
    const Parkour::Slide& slide = m_parkour.Sliding();
    const BodyFrame& ground = character_physics_support()->movement()->Frame();
    const Fvector& way = m_act.from.k;
    m_act.time += dt;
    m_act.speed = _min(m_act.speed + (gravity * ground.support_normal.dotproduct(way) - slide.friction) * dt,
        g_parkour_slide->fastest);
    const float goes = character_physics_support()->movement()->GetVelocity().dotproduct(way);
    const bool stopped = m_act.time > g_parkour_slide->steady_after && goes < slide.ends;
    if (stopped || m_act.speed < slide.ends || m_act.time > slide.longest || sense.wades ||
        (sense.support == SupportKind::None && m_act.time > g_parkour_slide->steady_after))
        m_movement.EndSlide();
    m_slide_sound.set_volume(clampr(goes / slide.from, 0.f, 1.f));
}

u32 CActor::PlanParkour(u32 wish, const MoveSense& sense, float dt)
{
    if (m_act.kind == ParkourAct::Kind::Kill)
    {
        GoOnKilling(wish);
        return wish & ~mcJump;
    }
    if (!m_parkour || !sense.alive)
        return wish;
    if (m_act.kind == ParkourAct::Kind::Slide)
    {
        GoOnSliding(sense, dt);
        return wish;
    }
    if (m_act.kind == ParkourAct::Kind::Obstacle)
    {
        m_act.time = float(Device.dwTimeGlobal - m_act.began) * 0.001f;
        const float share = m_act.Share();
        HearAct();
        if (IsActBarred(dt))
        {
            const Fvector there = m_act.room;
            const Fmatrix from = m_act.from;
            Stance stance = Stance::Upright;
            while (stance != Stance::Low && !HasRoomFor(stance, there, from))
                stance = Stance(u32(stance) + 1);
            SetDown(there, stance);
            return wish & ~mcJump;
        }
        if (share >= 1.f)
        {
            EndParkour(wish);
            return wish & ~mcJump;
        }
        Fvector feet = m_act.move->motion.Feet(share, m_act.place);
        feet.mad(m_act.off, m_act.Late());
        m_act.from.transform_tiny(Position(), feet);
        return wish & ~mcJump;
    }
    if (BeginSlide(wish, sense))
        return wish;

    const float waited = m_parkour_waits;
    m_parkour_waits = 0.f;
    if (!m_movement.MayClimb() || !sense.may_walk || sense.aims)
        return waited > 0.f ? wish | mcJump : wish;
    const bool goes_ahead = !(wish & mcAnyMove) || (wish & mcFwd);
    const bool jumps = goes_ahead && (wish & mcJump) && sense.may_jump;
    m_parkour_due -= dt;
    // A jump that was asked for on the run waits until he is by the obstacle, though the ground be uneven.
    if (waited > dt)
    {
        m_parkour_waits = waited - dt;
        return wish & ~mcJump;
    }
    if (m_movement.Mode() == MoveMode::Air && waited <= 0.f)
    {
        if (!jumps || !m_movement.JumpKeyGrips() || m_parkour_due > 0.f ||
            character_physics_support()->movement()->GetVelocity().y < -g_parkour->falls_too_fast)
            return wish;
        m_parkour_due = g_parkour->looks_for_edge_every;
        const auto choice = LookForObstacle(false, m_parkour.holds_on_from, false);
        return choice && choice->after <= 0.f && BeginParkour(*choice, sense) ? wish & ~mcJump : wish;
    }

    if (waited > 0.f || (jumps && !m_movement.JumpKeySpent()))
    {
        const auto choice = LookForObstacle(false, m_parkour.lowest, true);
        if (choice && choice->after > dt)
        {
            m_parkour_waits = choice->after;
            return wish & ~mcJump;
        }
        if (choice && choice->after <= dt && BeginParkour(*choice, sense))
            return wish & ~mcJump;
        return wish | mcJump;
    }

    if (!m_parkour.StepsByItself() || !(wish & mcFwd) || !sense.may_jump || m_movement.Mode() != MoveMode::Ground || m_parkour_due > 0.f ||
        m_movement.Posture() != Stance::Upright)
        return wish;
    m_parkour_due = g_parkour->looks_every;
    if (const auto choice = LookForObstacle(true, m_parkour.StepFrom(), false);
        choice && choice->after <= g_parkour->looks_every)
        BeginParkour(*choice, sense);
    return wish;
}

std::optional<CActor::ActPose> CActor::PoseOfAct() const
{
    ActPose act;
    act.frame = m_act.from;
    act.weight = 1.f - m_act.Late();
    act.leads = m_act.GoesOn();
    switch (m_act.kind)
    {
    case ParkourAct::Kind::Obstacle:
        act.pose = m_act.move->motion.At(m_act.Share(), m_act.place);
        act.pose.hands_are_free = m_act.HasHands();
        act.pose.Move(m_act.off * m_act.Late());
        if (g_hud_mirror < 0.f)
            act.pose.Mirror();
        break;
    case ParkourAct::Kind::Slide:
    {
        const BodyMotion& motion = m_parkour.Sliding().motion;
        act.frame.c = Position();
        act.pose = motion.Pose(motion.At(m_act.time / motion.Seconds()));
        act.pose.hands_are_free = false;
        if (g_hud_mirror < 0.f)
            act.pose.Mirror();
        break;
    }
    case ParkourAct::Kind::Kill:
        act.pose = m_act.kill->motion.Pose(m_act.kill->motion.At(m_act.Share()));
        act.pose.wrists_follow = true;
        for (Fvector* const place : {&act.pose.eye.place, &act.pose.hands[BodyPose::Left], &act.pose.hands[BodyPose::Right]})
            place->y += m_act.higher;
        act.pose.Move(m_act.off * m_act.Late());
        if (g_hud_mirror < 0.f)
            act.pose.Mirror();
        break;
    case ParkourAct::Kind::None:
        if (m_act.left <= 0.f)
            return {};
        act.frame.c = Position();
        act.pose = m_act.last;
        act.weight = motion::rises(m_act.left, 0.f, g_parkour->leaves_in);
        break;
    }
    return act;
}

const LookLimit* CActor::LookNow() const
{
    switch (m_act.kind)
    {
    case ParkourAct::Kind::Obstacle: return &m_act.move->look;
    case ParkourAct::Kind::Slide: return &m_parkour.Sliding().look;
    case ParkourAct::Kind::Kill: return &m_act.kill->look;
    default: return nullptr;
    }
}

float CActor::OffTheWay(float yaw) const { return angle_normalize_signed(yaw + m_act.from.k.getH()); }

void CActor::HoldLook(const LookLimit& limit, float dt)
{
    CCameraBase& eye = *cam_FirstEye();
    const Fvector2& frees = g_parkour_view->kill_frees_look;
    const float left = Damp::left(g_parkour_view->back_in, dt), off = OffTheWay(eye.yaw);
    // Who strikes has his eyes on the man at first.
    const float aside = m_act.kind == ParkourAct::Kind::Kill ?
        limit.aside * motion::rises(m_act.time, frees.x, frees.y) : limit.aside;
    eye.yaw += LookLimit::Back(off, aside, left) - off;
    eye.pitch = LookLimit::Back(eye.pitch, limit.up_and_down, left);
}

// The body stands in the pose, and the view is where its eye is. The hands of the motion are drawn from the eye of the
// motion itself: what they hold does not move when the player looks round.
void CActor::ShowAct(const ActPose& act, const Fvector& seen_from)
{
    if (IKinematics* const skeleton = smart_cast<IKinematics*>(Visual()))
    {
        BodyPose shown = act.pose;
        // The body he sees of himself ends at the neck. A back that is bent by what he holds would bring it before his eye:
        // it goes behind him, as on a walk. In a slide he lies back, and his chest is in view as it should be.
        const bool slid = !m_act.move && !m_act.kill;
        if (HUDview() && !slid && (m_act.kill || !shown.hands_are_free))
        {
            const float behind = g_parkour_view->neck_behind, aside = g_parkour_view->neck_aside;
            Fvector hips;
            act.frame.transform_tiny(hips, shown.hips.place);
            const Fvector neck = hips + PosedBody::NeckOverHips(*skeleton, XFORM()) - seen_from;
            const Fmatrix look = Fmatrix().setHPB(LookCamera().GetWorldYaw(), 0.f, 0.f);
            const float right = neck.dotproduct(look.i);
            hips.mad(look.k, _min(-behind - neck.dotproduct(look.k), 0.f));
            hips.mad(look.i, clampr(right, -aside, aside) - right);
            Fmatrix().invert(act.frame).transform_tiny(shown.hips.place, hips);
        }
        m_posed_body.Show(*skeleton, character_ik_controller(), XFORM(), act.frame, shown, act.weight);
    }
    if (!m_act.HasHands() || !g_player_hud)
        return;

    CameraPose eye;
    eye.place(act.frame);
    act.frame.transform_tiny(eye.position, act.pose.eye.place);
    turn_view(eye, act.pose.eye.turn, act.pose.eye.bank);
    Fmatrix place = eye.matrix();
    // The clip is of the right-handed ones, and it is the picture of it that is turned over.
    BodyPose pose = act.pose;
    if (g_hud_mirror < 0.f)
    {
        pose.Mirror();
        place.i.invert();
        place._14_ = -place._14_;
    }

    const BodyPose written = m_act.kill ? m_act.kill->motion.Pose(m_act.kill->motion.At(m_act.Share())) :
                                          m_act.move->motion.Written(m_act.Share());
    CameraPose frame;
    turn_view(frame, pose.eye.turn, pose.eye.bank);
    const auto way_of = [&](BodyPose::Side side) {
        const Fvector way = pose.hands[side] - pose.eye.place - (written.hands[side] - written.eye.place);
        return Fvector{way.dotproduct(frame.right()), way.dotproduct(frame.up()), way.dotproduct(frame.forward())};
    };
    g_player_hud->body_place(place, way_of(BodyPose::Right), way_of(BodyPose::Left));
}

// What the motion adds to where he looks himself.
void CActor::LookByAct(const ActPose& act, float fov, float dt)
{
    CCameraBase& eye = *cam_FirstEye();
    if (m_act.HasHands())
    {
        // His own look comes to the way he goes.
        eye.pitch = Damp::follow(eye.pitch, 0.f, Damp::left(g_parkour_view->ahead_in, dt));
    }
    const float down = -std::asin(clampr(eye.pose.forward().y, -1.f, 1.f));
    const float steepest = deg2rad(g_parkour_view->steepest);
    turn_view(eye.pose, clampr(down + act.pose.eye.turn, -steepest, steepest) - down, act.pose.eye.bank);

    if (this != Level().CurrentEntity() || psActorFlags.test(AF_NO_CLIP))
        return;
    CameraPose view = eye.pose;
    view.fov = fov;
    view.aspect = Device.fASPECT;
    const BoxSweep::Box wanted = eye_box(view);
    BoxSweep::Box box = wanted;
    Fbox region;
    region.set(wanted.centre, wanted.centre);
    region.grow(wanted.half.magnitude() + g_player_view->around);
    // The man in his hands is nearer to the eye than a wall may be, and what he does must not move the view.
    m_around_eye->gather(region, this, false, m_act.kill ? Level().Objects.net_Find(m_act.prey) : nullptr);
    m_around_eye->get_out(box);
    eye.pose.position.add(box.centre - wanted.centre);
}

void CActor::BeginEyeOfAct() { m_act.eye_left = g_parkour_view->settles_in; }

// So much of the view is not where it is to be yet.
Fvector CActor::EyeLate(float dt)
{
    m_act.eye_left = _max(m_act.eye_left - dt, 0.f);
    return m_act.eye_off * motion::rises(m_act.eye_left, 0.f, g_parkour_view->settles_in);
}
