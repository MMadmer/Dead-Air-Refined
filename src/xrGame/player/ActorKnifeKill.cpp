// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A kill with a knife: whom the player takes, where the two stand to each other, and when the blade goes in. The man himself
// is held in ai_stalker_held.cpp, by the same clock.
#include "StdAfx.h"

#include "player/Actor.h"
#include "Include/xrRender/Kinematics.h"
#include "base/Hit.h"
#include "item/Inventory.h"
#include "item/WeaponKnife.h"
#include "item/da_gamepad_feedback.h"
#include "item/player_hud.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "object/entity_alive.h"
#include "object/gore.h"
#include "player/KnifePrey.h"
#include "player/ParkourAct.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/CameraBase.h"
#include "xrCore/Tuning.h"

extern float g_hud_mirror;
extern int g_parkour_dbg;

namespace
{
// configs\engine\knife_kill.ltx
struct KnifeKillData
{
    u32 looks_every;
    float looks_level, around;
    shared_str throat, hips;
    float ground_from, blade_from, walks_off_after, pulls_out;

    void Read(const Tuning::Section& in)
    {
        in(looks_every, "looks_every");
        in(looks_level, "looks_level", EPS_L, 1.f);
        in(around, "around", 0.f);
        in(throat, "throat");
        in(hips, "hips");
        in(ground_from, "ground_from");
        in(blade_from, "blade_from");
        in(walks_off_after, "walks_off_after");
        in(pulls_out, "pulls_out");
    }
};
const Tuning::Table<KnifeKillData> g_knife_kill{"engine_knife_kill"};

Fvector place_of(CEntityAlive& man, u16 bone)
{
    Fvector place;
    man.XFORM().transform_tiny(place, smart_cast<IKinematics*>(man.Visual())->LL_GetTransform(bone).c);
    return place;
}

KnifePrey* prey_of(u16 id)
{
    IGameObject* const object = id == u16(-1) ? nullptr : Level().Objects.net_Find(id);
    return object ? knife_prey(*object) : nullptr;
}

Fvector flat(Fvector way)
{
    way.y = 0.f;
    return way;
}

// Stands there and looks along the ground.
Fmatrix standing(const Fvector& there, const Fvector& ahead)
{
    Fmatrix frame{Fidentity};
    frame.k = ahead;
    frame.j = {0.f, 1.f, 0.f};
    frame.i.crossproduct(frame.j, frame.k);
    frame.c = there;
    return frame;
}

Fvector turned_aside(const Fvector& ahead, float angle)
{
    const Fvector right{ahead.z, 0.f, -ahead.x};
    return ahead * std::cos(angle) + right * std::sin(angle);
}
} // namespace

std::optional<CActor::Prey> CActor::LookForPrey()
{
    const Fvector& eye = cam_FirstEye()->pose.position;
    Fvector ahead = flat(LookCamera().pose.forward());
    if (ahead.magnitude() < g_knife_kill->looks_level)
        return {};
    ahead.normalize();

    std::optional<Prey> best;
    float nearest = flt_max;
    xr_vector<IGameObject*> around;
    Level().ObjectSpace.GetNearest(around, Position(), m_knife_kills.reach + g_knife_kill->around, this);
    for (IGameObject* object : around)
    {
        KnifePrey* const found = knife_prey(*object);
        if (!found || !found->can_be_held())
            continue;
        CEntityAlive& man = found->body();
        if (std::abs(man.Position().y - Position().y) > m_knife_kills.steps)
            continue;
        IKinematics& skeleton = *smart_cast<IKinematics*>(man.Visual());
        const u16 neck = skeleton.LL_BoneID(g_knife_kill->throat), hips = skeleton.LL_BoneID(g_knife_kill->hips);
        if (neck == BI_NONE || hips == BI_NONE)
            continue;
        const Fvector throat = place_of(man, neck);
        const float height = throat.y - man.Position().y;
        if (height < m_knife_kills.lying_neck)
            continue;
        const bool low = height < m_knife_kills.low_neck;

        Fvector way = flat((low ? place_of(man, hips) : man.Position()) - Position());
        const float far = way.magnitude();
        if (far > m_knife_kills.reach || far < EPS_L)
            continue;
        way.div(far);
        const float off = std::acos(clampr(way.dotproduct(ahead), -1.f, 1.f));
        if (off > m_knife_kills.aside || far + off >= nearest)
            continue;

        // Nothing stands between the two.
        Fvector to_throat = throat - eye;
        const float until = to_throat.magnitude();
        collide::rq_result met;
        if (Level().ObjectSpace.RayPick(eye, to_throat.div(_max(until, EPS_L)), until, collide::rqtBoth, met, this) &&
            met.O != object && !(met.O && met.O->H_Root() == object))
            continue;

        Fvector faces = flat(man.XFORM().k);
        if (faces.magnitude() < EPS_L)
            continue;
        const bool alert = found->is_alert();
        const KnifeKill::Side side = KnifeKill::SideOf(faces.normalize(), way);
        nearest = far + off;
        best = Prey{found, side, low ? KnifeKill::Man::Low : alert ? KnifeKill::Man::Alert : KnifeKill::Man::Calm,
            alert && side != KnifeKill::Side::Behind, way};
    }
    return best;
}

std::optional<CActor::KillPlan> CActor::PlanKill(float chance, pcstr& why)
{
    const auto refuse = [&why](pcstr reason)
    {
        why = reason;
        return std::optional<KillPlan>{};
    };
    CInventoryItem* const carried = inventory().ItemFromSlot(KNIFE_SLOT);
    if (!m_knife_kills || !smart_cast<CWeaponKnife*>(carried) || inventory().IsSlotBlocked(carried))
        return refuse("no knife");
    if (m_act.GoesOn() || sitting() || !m_movement.MayClimb() || m_movement.Mode() != MoveMode::Ground)
        return refuse("his body is busy");
    const std::optional<Prey> prey = LookForPrey();
    if (!prey)
        return refuse("nobody before him");

    CEntityAlive& man = prey->man->body();
    KillPlan plan{.prey = *prey, .mirrored = g_hud_mirror < 0.f};
    refuse("no motion for how the man stands");
    for (const KnifeKill* const kill :
        m_knife_kills.Choose(plan.mirrored ? KnifeKill::Mirrored(prey->side) : prey->side, prey->how, chance))
    {
        plan.kill = kill;
        // The two stand to each other as the motion has them, on the spot of the man.
        plan.his = standing(man.Position(), turned_aside(prey->way, KnifeKill::Heading(prey->side)));
        if (prey->how == KnifeKill::Man::Low)
        {
            Fvector from_hips = kill->man_hips;
            if (plan.mirrored)
                from_hips.x = -from_hips.x;
            plan.his.transform_dir(from_hips);
            plan.his.c.sub(place_of(man, smart_cast<IKinematics*>(man.Visual())->LL_BoneID(g_knife_kill->hips)), from_hips);
        }
        Fvector there = plan.his.c;
        there.mad(prey->way, -kill->distance);
        there.y = man.Position().y;
        const float over = g_knife_kill->ground_from;
        collide::rq_result ground;
        if (!Level().ObjectSpace.RayPick(Fvector{there.x, there.y + over, there.z}, {0.f, -1.f, 0.f},
                over + m_knife_kills.steps, collide::rqtStatic, ground, this))
        {
            refuse("no ground before the man");
            continue;
        }
        there.y += over - ground.range;
        plan.own = standing(there, prey->way);
        if (std::abs(there.y - man.Position().y) > m_knife_kills.steps)
            refuse("the ground is higher or lower");
        else if (!HasRoomFor(Stance::Upright, there, plan.own, &man))
            refuse("no room before the man");
        else
            return plan;
    }
    return {};
}

bool CActor::MayKillByKnife()
{
    if (Device.dwTimeGlobal - m_kill_looked >= g_knife_kill->looks_every)
    {
        m_kill_looked = Device.dwTimeGlobal;
        pcstr why;
        m_kill_waits = PlanKill(0.f, why).has_value();
    }
    return m_kill_waits && !m_act.GoesOn();
}

bool CActor::KillByKnife(const CWeaponKnife* struck_with)
{
    CWeaponKnife* const knife = smart_cast<CWeaponKnife*>(inventory().ItemFromSlot(KNIFE_SLOT));
    if (struck_with && struck_with != knife)
        return false;
    pcstr why = "his body is busy";
    const std::optional<KillPlan> plan = PlanKill(::Random.randF(), why);
    if (!plan || !m_movement.AskClimb())
    {
        if (g_parkour_dbg)
            Msg("~ [knife] no kill: %s", why);
        return false;
    }
    const KnifeKill* const kill = plan->kill;
    CEntityAlive& man = plan->prey.man->body();
    const Fmatrix &his = plan->his, &frame = plan->own;
    const Fvector& there = frame.c;
    m_knife_kills.Played(*kill);
    LeaveAct();

    m_act.kind = ParkourAct::Kind::Kill;
    m_act.time = 0.f;
    m_act.began = Device.dwTimeGlobal;
    m_act.move = nullptr;
    m_act.kill = kill;
    m_act.prey = man.ID();
    m_act.place = {};
    m_act.seconds = kill->motion.Seconds();
    m_act.ends = Stance::Upright;
    m_act.heard = 0;
    m_act.bled = 0;
    m_act.from = frame;
    m_act.came_with = 0.f;
    m_act.comes_in = m_knife_kills.comes_in;
    m_act.higher = his.c.y - there.y;
    Fmatrix().invert(frame).transform_tiny(m_act.off, Position());
    const std::optional<ActPose> begins = PoseOfAct();
    Fvector eye;
    frame.transform_tiny(eye, begins->pose.eye.place);
    m_act.eye_off.sub(cam_FirstEye()->pose.position, eye);
    BeginEyeOfAct();

    plan->prey.man->hold({.kill = kill, .by = ID(), .began = m_act.began, .place = his, .mirrored = plan->mirrored,
        .low = plan->prey.how == KnifeKill::Man::Low, .cries = plan->prey.ready});
    m_parkour_hands.take({.owner = hands::Owner::Parkour, .left_item = true, .at_once = true});
    if (g_player_hud)
        g_player_hud->body_play(m_knife_kills.hands.c_str(), kill->hands.c_str(), m_act.seconds, 0.f, knife->HudSection());
    if (g_parkour_dbg)
        Msg("~ [knife] %s: [%s], neck %.2f, the ground %.2f higher", kill->name.c_str(), man.cName().c_str(),
            place_of(man, smart_cast<IKinematics*>(man.Visual())->LL_BoneID(g_knife_kill->throat)).y - man.Position().y, m_act.higher);
    AnswerMovement(m_movement.Follow(SenseMovement()));
    return true;
}

KnifePrey* CActor::HeldPrey() const
{
    KnifePrey* const prey = prey_of(m_act.prey);
    return prey && prey->held() && prey->body().g_Alive() ? prey : nullptr;
}

void CActor::GoOnKilling(u32 wish)
{
    const KnifeKill& kill = *m_act.kill;
    m_act.time = float(Device.dwTimeGlobal - m_act.began) * 0.001f;
    KnifePrey* const prey = HeldPrey();
    for (; prey && m_act.heard < kill.blows.size() && m_act.time >= kill.blows[m_act.heard].enters; ++m_act.heard)
        StickKnife(*prey);
    for (; prey && m_act.bled < m_act.heard && m_act.time >= kill.blows[m_act.bled].leaves; ++m_act.bled)
        PullKnife(prey->body());
    if (prey && m_act.time >= kill.lets_go)
        FinishPrey(*prey);

    // Somebody else has killed him, or has taken him away.
    const bool lost = !prey && m_act.time < kill.lets_go;
    if (KnifePrey* const gone = lost ? prey_of(m_act.prey) : nullptr)
        PullKnifeOut(gone->body());
    const bool walks_off = (wish & mcAnyMove) && m_act.time > kill.lets_go + g_knife_kill->walks_off_after;
    Fvector feet;
    m_act.from.transform_tiny(feet, m_act.off * m_act.Late());
    if (lost || walks_off || m_act.Share() >= 1.f)
        SetDown(feet, m_act.ends);
    else
        Position().set(feet);
}

void CActor::StickKnife(KnifePrey& prey)
{
    CEntityAlive& man = prey.body();
    const KnifeKill& kill = *m_act.kill;
    const std::optional<ActPose> act = PoseOfAct();
    const gore::Stab stab = kill.blows[m_act.heard].On(*smart_cast<IKinematics*>(man.Visual()), g_hud_mirror < 0.f);
    CWeaponKnife* const knife = smart_cast<CWeaponKnife*>(inventory().ItemFromSlot(KNIFE_SLOT));
    prey.doom();
    if (stab.bone == BI_NONE || !knife)
        return;
    Fvector fist;
    act->frame.transform_tiny(fist, act->pose.hands[g_hud_mirror < 0.f ? BodyPose::Left : BodyPose::Right]);
    const Fvector wound = place_of(man, stab.bone);
    Fvector way = wound - fist;
    way.normalize_safe();
    // The blade stops the wound it sits in: the blood comes as it leaves.
    const bool splash = Level().m_gore->rules().stab.empty();
    knife->StickInto(Fvector(wound).mad(way, -g_knife_kill->blade_from), way, !m_act.heard, splash);
    man.character_physics_support()->stabs()->strike(stab);
}

void CActor::PullKnife(CEntityAlive& man)
{
    const std::optional<ActPose> act = PoseOfAct();
    const gore::Stab stab = m_act.kill->blows[m_act.bled].On(*smart_cast<IKinematics*>(man.Visual()), g_hud_mirror < 0.f);
    if (stab.bone == BI_NONE)
        return;
    Fvector way;
    act->frame.transform_tiny(way, act->pose.hands[g_hud_mirror < 0.f ? BodyPose::Left : BodyPose::Right]);
    Fvector wound;
    Fmatrix().mul_43(man.XFORM(), smart_cast<IKinematics*>(man.Visual())->LL_GetTransform(stab.bone)).transform_tiny(wound, stab.at);
    way.sub(wound).normalize_safe();
    man.character_physics_support()->stabs()->open(stab, way);
    GamepadFeel::KnifeBlow(g_knife_kill->pulls_out);
}

void CActor::PullKnifeOut(CEntityAlive& man)
{
    for (; m_act.bled < m_act.heard; ++m_act.bled)
        PullKnife(man);
}

void CActor::FinishPrey(KnifePrey& prey)
{
    CEntityAlive& man = prey.body();
    PullKnifeOut(man);
    m_act.prey = u16(-1);
    CInventoryItem* const knife = inventory().ItemFromSlot(KNIFE_SLOT);
    const u16 bone = m_act.kill->blows.back().On(*smart_cast<IKinematics*>(man.Visual()), g_hud_mirror < 0.f).bone;
    // He is let down rather than thrown: the blow has been struck long ago.
    Fvector down = m_act.from.k;
    down.y = -1.f;
    down.normalize();
    SHit blow(m_knife_kills.power, down, this, bone == BI_NONE ? u16(0) : bone, Fvector{0.f, 0.f, 0.f}, m_knife_kills.impulse,
        ALife::eHitTypeWound, 1.f, false);
    blow.whoID = ID();
    blow.weaponID = knife ? knife->object().ID() : ID();
    prey.finish(blow);
    // A script may have refused, and some are proof against a blade.
    if (man.g_Alive())
        prey.let_go();
}

void CActor::LetPreyGo()
{
    if (m_act.kind != ParkourAct::Kind::Kill)
        return;
    if (KnifePrey* const prey = HeldPrey())
    {
        if (m_act.heard)
            FinishPrey(*prey);
        else
            prey->let_go();
    }
    m_act.prey = u16(-1);
}
