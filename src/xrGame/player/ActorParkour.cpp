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
#include "object/CharacterPhysicsSupport.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "object/surface_fx.h"
#include "object/surface_trace.h"
#include "player/ActorCondition.h"
#include "player/CameraClearance.h"
#include "player/CharacterBoxes.h"
#include "player/ParkourAct.h"
#include "player/PosedBody.h"
#include "xrEngine/CameraBase.h"
#include "xrPhysics/IElevatorState.h"

extern float g_hud_mirror;
int g_parkour_dbg = 0;

namespace
{
constexpr float falls_too_fast = 6.f; // metres a second: nobody takes hold of an edge at such a speed
constexpr float looks_for_edge_every = 0.05f, looks_for_step_every = 0.08f; // seconds
constexpr float steady_after = 0.2f; // seconds a slide gathers its speed
constexpr float straight_down = deg2rad(80.f);
constexpr float gravity = 9.81f;
constexpr float fastest_slide = 9.f;
constexpr float eye_settles_in = 0.18f;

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

struct Voice
{
    pcstr name;
    u32 takes;
};

// By ParkourMove::Sign; the feet are heard by what they step on.
constexpr Voice voices[]{{nullptr, 0}, {nullptr, 0}, {"palm", 4}, {"palm", 4}, {"cloth", 4}, {"effort_soft", 4},
    {"effort_medium", 5}, {"effort_hard", 3}, {"breath", 2}};
static_assert(std::size(voices) == size_t(ParkourMove::Sign::Count));
constexpr Voice slide_voice{"slide", 3};

void play(ref_sound& sound, const Voice& voice, IGameObject* owner, float volume)
{
    string_path name;
    xr_sprintf(name, "dead_air_x64" DELIMITER "parkour" DELIMITER "%s_%u", voice.name, ::Random.randI(voice.takes) + 1);
    sound.create(name, st_Effect, sg_SourceType);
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
    const auto choice = LookForObstacle(false, m_parkour.Moves().front().lowest);
    return choice && choice->after <= 0.f && choice->move->hands.size();
}

float CActor::StaminaToSpend() const { return GodMode() ? 1.f : conditions().GetPower(); }

std::optional<Parkour::Choice> CActor::LookForObstacle(bool by_itself, float lowest)
{
    const CPHMovementControl& control = *character_physics_support()->movement();
    const BodyFrame feet = WalkFrame();
    const Parkour::Asker asker{
        .speed = _max(control.Frame().flat(control.GetVelocity()).dotproduct(feet.forward), 0.f),
        .weight = inventory().TotalWeight() / _max(MaxCarryWeight(), 1.f),
        .stamina = StaminaToSpend(),
        .by_itself = by_itself,
    };
    ObstacleSearch search;
    search.reach = m_parkour.Reach(asker.speed, by_itself);
    search.lowest = lowest;
    search.highest = by_itself ? m_parkour.StepTo() : m_parkour.highest;
    search.drop = m_parkour.down_most;

    const RoomOfBody room(*m_around_body);
    if (by_itself)
    {
        // Mostly there is nothing, and little is asked to know that.
        m_around_body->gather_for_body(before(feet, 0.25f, lowest - 0.15f, lowest, search.reach + 0.1f), this);
        if (!search.IsMet(feet, room))
            return {};
    }
    constexpr float over_the_top = 2.1f, behind_it = 1.f;
    const float ahead = search.reach + search.deepest + behind_it;
    m_around_body->gather_for_body(
        before(feet, 0.6f + ahead * 0.3f, -search.drop - 0.1f, search.highest + over_the_top, ahead), this);
    const std::optional<Obstacle> obstacle = search.Find(feet, room);
    std::optional<Parkour::Choice> choice = obstacle ? m_parkour.Choose(*obstacle, asker) : std::nullopt;
    if (g_parkour_dbg && !by_itself && (obstacle || lowest <= m_parkour.Moves().front().lowest))
    {
        if (!obstacle)
            Msg("~ [parkour] %s, at %.1f m/s", search.miss, asker.speed);
        else
            Msg("~ [parkour] %s%s: %.2f high in %.2f m, %s%.2f deep, on it %s, behind it %s %.2f lower, %.2f over it, at %.1f m/s, stamina %.2f",
                choice ? choice->move->name.c_str() : "nothing fits", choice && choice->after > 0.f ? " soon" : "", obstacle->top,
                obstacle->distance, obstacle->ends ? "" : "over ", obstacle->depth, obstacle->on_top ? "room" : "no room",
                obstacle->behind ? "room" : "no room", -obstacle->beyond, obstacle->headroom, asker.speed, asker.stamina);
    }
    return choice;
}

bool CActor::BeginParkour(const Parkour::Choice& choice, const MoveSense& sense)
{
    const bool has_hands = choice.move->hands.size();
    if (!m_movement.AskClimb(!has_hands))
        return false;
    LeaveAct();

    m_act.kind = ParkourAct::Kind::Obstacle;
    m_act.time = 0.f;
    m_act.move = choice.move;
    m_act.place = choice.place;
    m_act.seconds = choice.seconds;
    m_act.ends = choice.ends;
    m_act.heard = 0;
    BodyFrame from = WalkFrame();
    from.forward = choice.way;
    m_act.from = from.matrix();
    m_act.off = Fvector{}.sub(choice.move->motion.Feet(m_act.Share(), m_act.place));

    const Fvector eye = choice.move->motion.At(m_act.Share(), m_act.place).eye.place + m_act.off;
    Fvector there;
    m_act.from.transform_tiny(there, eye);
    m_act.eye_off.sub(cam_FirstEye()->pose.position, there);
    m_act.eye_left = eye_settles_in;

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
        if (const Voice& voice = voices[u32(event.sign)]; voice.name)
        {
            play(m_parkour_sounds[u32(event.sign)], voice, this, event.power);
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

void CActor::EndParkour(u32 wish)
{
    const ParkourAct act = m_act;
    CPHMovementControl& control = *character_physics_support()->movement();
    act.from.transform_tiny(Position(), act.move->motion.Feet(1.f, act.place));
    LeaveAct();
    m_movement.EndClimb();
    AnswerMovement(m_movement.Follow(SenseMovement()));

    CharacterBoxes boxes(control);
    if (act.ends > m_movement.Posture())
    {
        m_movement.GetLower(act.ends);
        boxes.Put(act.ends);
    }
    ForceTransform(Fmatrix{XFORM()});

    Fvector velocity{0.f, 0.f, 0.f};
    if (wish & mcFwd)
        velocity.mul(act.from.k, act.move->motion.LeavesAt() * act.move->motion.Seconds() / act.seconds);
    // The rest of a deep way down.
    if (act.move->motion.GoesOver() && act.place.beyond <= ObstacleMotion::DownTo(-flt_max, act.place.top))
        velocity.mad(act.from.j, -2.5f);
    control.SetVelocity(velocity);
}

// The body, the view and the hands are his own again, by and by.
void CActor::LeaveAct()
{
    if (!m_act.GoesOn())
        return;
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
        m_act.eye_left = eye_settles_in;
        m_act.left = ParkourAct::leaves_in;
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
    m_parkour_waits = 0.f;
    m_posed_body.Leave(smart_cast<IKinematics*>(Visual()), character_ik_controller());
}

bool CActor::BeginSlide(u32 wish, const MoveSense& sense)
{
    const Parkour::Slide& slide = m_parkour.Sliding();
    if (!slide || !(wish & mcCrouch) || m_movement.Mode() != MoveMode::Ground || m_movement.Posture() != Stance::Upright ||
        !(MovingState() & mcSprint) || sense.aims || sense.wades)
        return false;
    const CPHMovementControl& control = *character_physics_support()->movement();
    Fvector way = control.Frame().flat(control.GetVelocity());
    const float speed = way.magnitude();
    const float stamina = slide.stamina + slide.stamina_by_weight * inventory().TotalWeight() / _max(MaxCarryWeight(), 1.f);
    if (speed < slide.from || StaminaToSpend() < stamina || !m_movement.AskSlide())
        return false;

    LeaveAct();
    m_act.kind = ParkourAct::Kind::Slide;
    m_act.time = 0.f;
    m_act.move = nullptr;
    m_act.off = {};
    m_act.speed = speed * slide.push;
    BodyFrame from = WalkFrame();
    from.forward.div(way, speed);
    m_act.from = from.matrix();
    const Fvector& eye = cam_FirstEye()->pose.position;
    Fvector there;
    m_act.from.transform_tiny(there, slide.motion.Pose(slide.motion.At(0.f)).eye.place);
    m_act.eye_off.sub(eye, there);
    m_act.eye_left = eye_settles_in;
    // The key of a crouch that is switched on has begun the slide and nothing more.
    if (m_movement.CrouchStays())
        m_movement.HoldCrouch();
    if (!GodMode())
        conditions().PowerHit(stamina, true);
    play(m_slide_sound, slide_voice, this, 1.f);
    play(m_parkour_sounds[u32(ParkourMove::Sign::Cloth)], voices[u32(ParkourMove::Sign::Cloth)], this, 0.6f);
    AnswerMovement(m_movement.Follow(sense));
    return true;
}

void CActor::GoOnSliding(u32 wish, const MoveSense& sense, float dt)
{
    const Parkour::Slide& slide = m_parkour.Sliding();
    const BodyFrame& ground = character_physics_support()->movement()->Frame();
    const Fvector& way = m_act.from.k;
    m_act.time += dt;
    m_act.speed = _min(m_act.speed + (gravity * ground.support_normal.dotproduct(way) - slide.friction) * dt, fastest_slide);
    const float goes = character_physics_support()->movement()->GetVelocity().dotproduct(way);
    const bool stopped = m_act.time > steady_after && goes < slide.ends;
    const bool jumps = (wish & mcJump) && !m_movement.JumpKeySpent() && sense.may_jump &&
        CharacterBoxes(*character_physics_support()->movement()).Fits(Stance::Upright);
    if (stopped || jumps || m_act.speed < slide.ends || m_act.time > slide.longest || sense.wades ||
        (sense.support == SupportKind::None && m_act.time > steady_after))
    {
        LeaveAct();
        m_movement.EndSlide();
        AnswerMovement(m_movement.Follow(sense));
        return;
    }
    m_slide_sound.set_volume(clampr(goes / slide.from, 0.f, 1.f));
}

u32 CActor::PlanParkour(u32 wish, const MoveSense& sense, float dt)
{
    if (!m_parkour)
        return wish;
    if (m_act.kind == ParkourAct::Kind::Slide)
        GoOnSliding(wish, sense, dt);
    if (m_act.kind == ParkourAct::Kind::Obstacle)
    {
        m_act.time += dt;
        const float share = m_act.Share();
        HearAct();
        if (share >= 1.f)
        {
            EndParkour(wish);
            return wish & ~mcJump;
        }
        Fvector feet = m_act.move->motion.Feet(share, m_act.place);
        feet.mad(m_act.off, m_act.Late());
        m_act.from.transform_tiny(Position(), feet);
        m_movement.KeepClimbing();
        return wish & ~mcJump;
    }
    if (m_act.kind == ParkourAct::Kind::Slide || BeginSlide(wish, sense))
        return wish;

    const float waited = m_parkour_waits;
    m_parkour_waits = 0.f;
    if (!m_movement.MayClimb() || !sense.may_walk || sense.aims)
        return waited > 0.f ? wish | mcJump : wish;
    const bool goes_ahead = !(wish & mcAnyMove) || (wish & mcFwd);
    const bool jumps = goes_ahead && (wish & mcJump) && sense.may_jump;
    m_parkour_due -= dt;
    if (m_movement.Mode() == MoveMode::Air)
    {
        if (!jumps || m_parkour_due > 0.f || character_physics_support()->movement()->GetVelocity().y < -falls_too_fast)
            return wish;
        m_parkour_due = looks_for_edge_every;
        const auto choice = LookForObstacle(false, m_parkour.holds_on_from);
        return choice && choice->after <= 0.f && BeginParkour(*choice, sense) ? wish & ~mcJump : wish;
    }

    // A jump that was asked for on the run waits until he is by the obstacle.
    if (waited > dt)
    {
        m_parkour_waits = waited - dt;
        return wish & ~mcJump;
    }
    if (waited > 0.f || (jumps && !m_movement.JumpKeySpent()))
    {
        const auto choice = LookForObstacle(false, m_parkour.Moves().front().lowest);
        if (choice && choice->after > dt)
        {
            m_parkour_waits = choice->after;
            return wish & ~mcJump;
        }
        if (choice && choice->after <= dt && BeginParkour(*choice, sense))
            return wish & ~mcJump;
        return wish | mcJump;
    }

    if (!m_parkour.StepsByItself() || !(wish & mcFwd) || m_movement.Mode() != MoveMode::Ground || m_parkour_due > 0.f ||
        m_movement.Posture() != Stance::Upright)
        return wish;
    m_parkour_due = looks_for_step_every;
    if (const auto choice = LookForObstacle(true, m_parkour.StepFrom()); choice && choice->after <= looks_for_step_every)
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
        break;
    case ParkourAct::Kind::Slide:
    {
        const BodyMotion& motion = m_parkour.Sliding().motion;
        act.frame.c = Position();
        act.pose = motion.Pose(motion.At(m_act.time / motion.Seconds()));
        act.pose.hands_are_free = false;
        break;
    }
    case ParkourAct::Kind::None:
        if (m_act.left <= 0.f)
            return {};
        act.frame.c = Position();
        act.pose = m_act.last;
        act.weight = motion::rises(m_act.left, 0.f, ParkourAct::leaves_in);
        break;
    }
    return act;
}

// The body stands in the pose, and the view is where its eye is. The hands of the motion are drawn from the eye of the
// motion itself: what they hold does not move when the player looks round.
void CActor::ShowAct(const ActPose& act)
{
    BodyPose pose = act.pose;
    const bool mirrored = g_hud_mirror < 0.f;
    if (mirrored)
        pose.Mirror();
    if (IKinematics* const skeleton = smart_cast<IKinematics*>(Visual()))
        m_posed_body.Show(*skeleton, character_ik_controller(), XFORM(), act.frame, pose, act.weight);
    if (!m_act.HasHands() || !g_player_hud)
        return;

    CameraPose eye;
    eye.place(act.frame);
    act.frame.transform_tiny(eye.position, pose.eye.place);
    turn_view(eye, pose.eye.turn, pose.eye.bank);
    Fmatrix place = eye.matrix();
    if (mirrored)
    {
        place.i.invert();
        place._14_ = -place._14_;
    }

    const BodyPose written = m_act.move->motion.Written(m_act.Share());
    CameraPose frame;
    turn_view(frame, act.pose.eye.turn, act.pose.eye.bank);
    const auto way_of = [&](BodyPose::Side side) {
        const Fvector way = act.pose.hands[side] - act.pose.eye.place - (written.hands[side] - written.eye.place);
        return Fvector{way.dotproduct(frame.right()), way.dotproduct(frame.up()), way.dotproduct(frame.forward())};
    };
    g_player_hud->body_place(place, way_of(BodyPose::Right), way_of(BodyPose::Left));
}

// What the motion adds to where he looks himself.
void CActor::LookByAct(const ActPose& act, float fov, float dt)
{
    CCameraBase& eye = *cam_FirstEye();
    const float bank = g_hud_mirror < 0.f ? -act.pose.eye.bank : act.pose.eye.bank;
    if (m_act.HasHands())
    {
        // His own look comes to the way he goes.
        constexpr float half_life = 0.18f;
        eye.pitch = Damp::follow(eye.pitch, 0.f, Damp::left(half_life, dt));
    }
    const float down = -std::asin(clampr(eye.pose.forward().y, -1.f, 1.f));
    turn_view(eye.pose, clampr(down + act.pose.eye.turn, -straight_down, straight_down) - down, bank);

    if (this != Level().CurrentEntity() || psActorFlags.test(AF_NO_CLIP))
        return;
    CameraPose view = eye.pose;
    view.fov = fov;
    view.aspect = Device.fASPECT;
    const BoxSweep::Box wanted = eye_box(view);
    BoxSweep::Box box = wanted;
    Fbox region;
    region.set(wanted.centre, wanted.centre);
    region.grow(wanted.half.magnitude() + 0.25f);
    m_around_eye->gather(region, this, false);
    m_around_eye->get_out(box);
    eye.pose.position.add(box.centre - wanted.centre);
}

// So much of the view is not where it is to be yet.
Fvector CActor::EyeLate(float dt)
{
    m_act.eye_left = _max(m_act.eye_left - dt, 0.f);
    return m_act.eye_off * motion::rises(m_act.eye_left, 0.f, eye_settles_in);
}
