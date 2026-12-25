#include "StdAfx.h"

#include "object/IKLimbsController.h"

#include "object/PhysicsShellHolder.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Animation/Motion.hpp"
#include "xrEngine/EnnumerateVertices.h"
#include "object/GameObject.h"

#ifdef DEBUG
#include "base/PHDebug.h"
#endif

namespace
{
// The feet of a creature that was not drawn for longer begin anew.
constexpr float limbs_unseen = 0.25f;
constexpr float limbs_body_speed = 0.2f; // of the body on its way to where all feet reach the ground, m/s
constexpr float limbs_look_ahead = 1.5f; // seconds
constexpr float limbs_settle = 0.2f; // of a foot whose next step is not known, seconds
constexpr float limbs_rise = 0.5f; // of such a foot with the ground under it, metres
constexpr float limbs_knee_range = 2.f * PI / 3.f; // of a joint without limits

const char* const limbs_of_a_biped[] = {
    "bip01_l_thigh,bip01_l_calf,bip01_l_foot,bip01_l_toe0",
    "bip01_r_thigh,bip01_r_calf,bip01_r_foot,bip01_r_toe0",
};
const char* const limbs_that_hold[] = {
    "bip01_l_upperarm,bip01_l_forearm,bip01_l_hand",
    "bip01_r_upperarm,bip01_r_forearm,bip01_r_hand",
    limbs_of_a_biped[0],
    limbs_of_a_biped[1],
};
static_assert(std::size(limbs_that_hold) == LimbHolds::Limbs);

class farthest_vertex final : public SEnumVerticesCallback
{
public:
    farthest_vertex(const Fmatrix& to_space, const Fvector& start, const Fvector& along)
        : point(start), m_to_space(to_space), m_along(along) {}

    void operator()(const Fvector& vertex) override
    {
        Fvector p;
        m_to_space.transform_tiny(p, vertex);
        if (p.dotproduct(m_along) > point.dotproduct(m_along))
            point = p;
    }

    Fvector point;

private:
    Fmatrix m_to_space;
    Fvector m_along;
};

void collect_bones(const CBoneData& bone, const u16 stop, xr_vector<u16>& into)
{
    for (const CBoneData* child : bone.children)
    {
        if (child->GetSelfID() == stop)
            continue;
        into.push_back(child->GetSelfID());
        collect_bones(*child, stop, into);
    }
}

// The knee's range is told by its joint, on the axis next to the hinge.
float knee_range(const CBoneData& calf, const Fvector& hinge)
{
    const int axis = _abs(hinge.x) > _abs(hinge.y) ? (_abs(hinge.x) > _abs(hinge.z) ? 0 : 2) :
                                                     (_abs(hinge.y) > _abs(hinge.z) ? 1 : 2);
    const Fvector2& limit = calf.IK_data.limits[axis].limit;
    const float range = std::max(_abs(limit.x), _abs(limit.y));
    return range > EPS_L ? range : limbs_knee_range;
}

// Neither hidden nor held by a body of the physics.
bool moves_freely(IKinematics& K, const u16 bone)
{
    return K.LL_GetBoneVisible(bone) && !K.LL_GetBoneInstance(bone).body_hides_motions();
}

Fmatrix in_world(const CGameObject& object, const Fmatrix& place) { return Fmatrix().mul_43(object.XFORM(), place); }

Fvector up_of(const CGameObject& object) { return Fvector().normalize(object.XFORM().j); }

// How far the ground under a point is over the floor its body stands on.
float ground_over_floor(const limbs::Contact& ground, const Fvector& point, const Fvector& floor, const Fvector& up)
{
    const float over_ground =
        Fvector().sub(point, ground.point).dotproduct(ground.normal) / std::max(ground.normal.dotproduct(up), 0.5f);
    return std::clamp(Fvector().sub(point, floor).dotproduct(up) - over_ground, -limbs_rise, limbs_rise);
}
} // namespace

void CIKLimbsController::Create(CGameObject* O)
{
    VERIFY(O);
    m_object = O;
    m_legs_blend = {};
    IKinematics* K = smart_cast<IKinematics*>(O->Visual());
    VERIFY(K);

    CInifile* settings = K->LL_UserData();
    const bool described = settings && settings->section_exist("ik");
    const u16 count = described ? settings->r_u16("ik", "num_limbs") : u16(std::size(limbs_of_a_biped));
    if (described && settings->line_exist("ik", "step_height"))
        m_step_height = settings->r_float("ik", "step_height");
    for (u16 number = 0; number < count; ++number)
    {
        if (limb found{}; find_limb(*K, number, found))
            m_limbs.push_back(std::move(found));
    }
    m_goals.resize(m_limbs.size(), Fidentity);
    m_spans.reserve(m_limbs.size());

    // The legs bend before whatever else is hung on the pose sees it.
    O->add_visual_callback(IKVisualCallback);
    std::swap(O->visual_callbacks().front(), O->visual_callbacks().back());
}

bool CIKLimbsController::find_bones(IKinematics& K, const char* names, limb_bones& found)
{
    for (int i = 0; i < parts; ++i)
    {
        string128 name;
        found.bones[i] = K.LL_BoneID(_GetItem(names, i, name));
    }
    if (found.bones[part_toe] == BI_NONE)
        found.bones[part_toe] = found.bones[part_foot];
    if (std::find(found.bones, found.bones + parts, BI_NONE) != found.bones + parts)
        return false;

    for (int i = 0; i < parts; ++i)
    {
        const u16 next = i + 1 < parts ? found.bones[i + 1] : BI_NONE;
        if (next != found.bones[i])
            collect_bones(K.LL_GetData(found.bones[i]), next, found.carried[i]);
    }

    xr_vector<Fmatrix> binds;
    K.LL_GetBindTransform(binds);
    const limbs::Joints bind{
        binds[found.bones[part_thigh]], binds[found.bones[part_calf]], binds[found.bones[part_foot]]};
    Fvector hinge = limbs::shape_of(bind, 0.f).hinge;
    bind.hip.transform_dir(hinge);
    Fmatrix().invert(bind.knee).transform_dir(hinge);
    found.shape = limbs::shape_of(bind, knee_range(K.LL_GetData(found.bones[part_calf]), hinge));
    return true;
}

bool CIKLimbsController::find_limb(IKinematics& K, const u16 number, limb& found) const
{
    CInifile* settings = K.LL_UserData();
    string64 section;
    xr_sprintf(section, "ik_limb%u", number);
    const bool described = settings && settings->section_exist("ik") && settings->section_exist(section);
    if (!described && number >= std::size(limbs_of_a_biped))
    {
        Msg("! %s: [ik] num_limbs counts a limb of [%s], and there is none", m_object->cNameVisual().c_str(), section);
        return false;
    }

    if (!find_bones(K, described ? settings->r_string(section, "bones") : limbs_of_a_biped[number], found))
    {
        if (described)
            Msg("! %s: [%s] names bones the model has not", m_object->cNameVisual().c_str(), section);
        return false;
    }
    found.number = number;

    Fvector normal{1.f, 0.f, 0.f}, direction{0.f, 0.f, 1.f};
    bool by_toe = false;
    if (described)
    {
        by_toe = settings->line_exist(section, "align_toe") && settings->r_bool(section, "align_toe");
        if (settings->line_exist(section, "foot_normal"))
            normal = settings->r_fvector3(section, "foot_normal");
        if (settings->line_exist(section, "foot_direction"))
            direction = settings->r_fvector3(section, "foot_direction");
    }
    measure_sole(K, found, by_toe, normal, direction);
    return true;
}

// The normal leads out of the sole and the direction to the toe, in the space of the toe or of the foot.
void CIKLimbsController::measure_sole(
    IKinematics& K, limb& leg, const bool by_toe, Fvector normal, Fvector direction) const
{
    const u16 foot_bone = leg.bones[part_foot], toe_bone = leg.bones[part_toe];
    xr_vector<Fmatrix> binds;
    K.LL_GetBindTransform(binds);
    const Fmatrix to_foot = Fmatrix().invert(binds[foot_bone]);
    const Fmatrix toe_in_foot = Fmatrix().mul_43(to_foot, binds[toe_bone]);
    if (by_toe)
    {
        toe_in_foot.transform_dir(normal);
        toe_in_foot.transform_dir(direction);
    }
    normal.normalize_safe();
    direction.normalize_safe();

    const auto farthest = [&](const u16 bone, const Fvector& start, Fvector along)
    {
        farthest_vertex vertex(to_foot, start, along.normalize_safe());
        K.EnumBoneVertices(vertex, bone);
        return vertex.point;
    };
    const Fvector none{0.f, 0.f, 0.f};
    Fvector tip = farthest(toe_bone, toe_in_foot.c, Fvector().add(normal, direction));
    const Fvector sole = farthest(foot_bone, none, normal);
    tip.mad(normal, std::max(0.f, Fvector().sub(sole, tip).dotproduct(normal)));
    leg.heel = farthest(foot_bone, none, Fvector().sub(normal, direction));
    // The heel's edge is round.
    leg.heel.mad(direction, 0.2f * Fvector().sub(tip, leg.heel).dotproduct(direction));

    leg.side.lerp(tip, leg.heel, 0.5f);
    leg.side.mad(Fvector().crossproduct(normal, direction), 0.4f * tip.distance_to(leg.heel));
    Fmatrix().invert(toe_in_foot).transform_tiny(leg.tip, tip);
}

void CIKLimbsController::Destroy(CGameObject* O)
{
    O->remove_visual_callback(IKVisualCallback);
    m_limbs.clear();
}

void CIKLimbsController::PlayLegs(const BlendRef& b)
{
    m_legs_blend = b;
#ifdef DEBUG
    IKinematicsAnimated* skeleton_animated = m_object->Visual()->dcast_PKinematicsAnimated();
    VERIFY(skeleton_animated);
    const CMotionDef& MD = *skeleton_animated->LL_GetMotionDef(b->motionID);
    if (MD.marks.empty() && (MD.flags & esmUseFootSteps))
    {
        const auto name = skeleton_animated->LL_MotionDefName_dbg(b->motionID);
        Msg("! No foot stseps for animation: animation name: %s, animation set: %s ", name.first, name.second);
    }
#endif
}

void CIKLimbsController::Hold(const LimbHolds& holds)
{
    m_holds = holds;
    if (!holds.held || m_holding_known)
        return;
    m_holding_known = true;
    IKinematics& K = *m_object->Visual()->dcast_PKinematics();
    for (u8 i = 0; i < LimbHolds::Limbs; ++i)
    {
        holding_limb found{};
        found.which = LimbHolds::Limb(i);
        if (find_bones(K, limbs_that_hold[i], found))
            m_holding.push_back(std::move(found));
    }
}

bool CIKLimbsController::is_free(IKinematics& K, const limb_bones& limb)
{
    return std::all_of(limb.bones, limb.bones + parts, [&K](const u16 bone) { return moves_freely(K, bone); });
}

// The foot, or the hand, comes to the goal in the space of the model, the toe with it and out of the ground, and what
// hangs on the bones goes with them.
void CIKLimbsController::bend(
    IKinematics& K, const limb_bones& limb, const Fmatrix& goal, const Fvector& toe_tip, const limbs::Contact& ground)
{
    Fmatrix* const bones[] = {&K.LL_GetTransform(limb.bones[part_thigh]), &K.LL_GetTransform(limb.bones[part_calf]),
        &K.LL_GetTransform(limb.bones[part_foot]), &K.LL_GetTransform(limb.bones[part_toe])};
    const Fmatrix before[] = {*bones[part_thigh], *bones[part_calf], *bones[part_foot], *bones[part_toe]};
    const Fmatrix& ankle = before[part_foot];
    if (!ankle.c.similar(goal.c, EPS) || !ankle.i.similar(goal.i, EPS) || !ankle.j.similar(goal.j, EPS))
    {
        limbs::Joints joints{before[part_thigh], before[part_calf], before[part_foot]};
        limbs::reach(joints, limb.shape, goal);
        *bones[part_thigh] = joints.hip;
        *bones[part_calf] = joints.knee;
        *bones[part_foot] = joints.ankle;
    }
    if (limb.bones[part_toe] != limb.bones[part_foot])
    {
        const Fmatrix toe_in_foot = Fmatrix().mul_43(Fmatrix().invert(before[part_foot]), before[part_toe]);
        bones[part_toe]->mul_43(*bones[part_foot], toe_in_foot);
        limbs::clear_toe(*bones[part_toe], toe_tip, ground);
    }
    for (int own = 0; own < parts; ++own)
    {
        if (limb.carried[own].empty())
            continue;
        const Fmatrix by = Fmatrix().mul_43(*bones[own], Fmatrix().invert(before[own]));
        for (const u16 bone : limb.carried[own])
        {
            if (moves_freely(K, bone))
                K.LL_GetTransform(bone).mulA_43(by);
        }
    }
}

void CIKLimbsController::hold_limbs(IKinematics& K, const Fmatrix& to_model)
{
    if (!m_holds.held)
        return;
    for (const holding_limb& limb : m_holding)
    {
        const u8 bit = u8(1 << limb.which);
        if (!(m_holds.held & bit) || !is_free(K, limb))
            continue;
        Fmatrix goal = Fmatrix().mul_43(to_model, m_holds.places[limb.which]);
        if (!(m_holds.turned & bit))
        {
            const Fvector there = goal.c;
            goal = K.LL_GetTransform(limb.bones[part_foot]);
            goal.c = there;
        }
        bend(K, limb, goal, {}, {});
    }
}

// The foot with its ankle there, as the motions have it.
limbs::Footing CIKLimbsController::footing(const limb& leg, const Fmatrix& ankle) const
{
    limbs::Footing foot{.ankle = ankle};
    Fmatrix().mul_43(Fmatrix().invert(leg.ankle), leg.toe_bone).transform_tiny(foot.toe, leg.tip);
    ankle.transform_tiny(foot.toe);
    ankle.transform_tiny(foot.heel, leg.heel);
    ankle.transform_tiny(foot.side, leg.side);
    return foot;
}

// What is under the foot, where a foot in the air will come down, and what that will ask of the body.
void CIKLimbsController::look_under(IKinematics& K, limb& leg, const Fvector& up, const bool marked)
{
    const auto height = [&up](const limbs::Footing& foot, const Fvector& stands) {
        return Fvector().sub(stands, foot.ankle.c).dotproduct(up);
    };
    const limbs::Footing now = footing(leg, in_world(*m_object, leg.ankle));
    leg.contact = leg.below.under(now, up, *m_object);
    if (leg.contact.touched)
    {
        leg.ground_height = leg.steps ? height(now, limbs::lay(now, leg.contact, up, limbs::Lay::Stand).c) :
                                        ground_over_floor(leg.contact, now.ankle.c, m_object->XFORM().c, up);
    }
    if (leg.steps || !marked)
        return;

    float time;
    if (!ik_anim_state::time_step_begin(K.dcast_PKinematicsAnimated(), *m_legs_blend, leg.number, time) ||
        time > limbs_look_ahead)
        return;

    Fmatrix hip, ankle;
    K.Bone_GetAnimPos(hip, leg.bones[part_thigh], u8(-1), false, {}, time);
    K.Bone_GetAnimPos(ankle, leg.bones[part_foot], u8(-1), false, {}, time);
    const Fmatrix place = m_course.after(time);
    hip.mulA_43(place);
    ankle.mulA_43(place);
    const limbs::Footing foot = footing(leg, ankle);
    const limbs::Contact& ground = leg.ahead.under(foot, up, *m_object);
    if (!ground.touched)
        return;
    const Fvector lands = limbs::lay(foot, ground, up, limbs::Lay::Stand).c;
    leg.lands = true;
    leg.lands_in = time;
    leg.landing = limbs::span_of(hip.c, lands, up, limbs::reach_of(leg.shape, hip.c.distance_to(ankle.c)));
    leg.ground_height = height(foot, lands);
    leg.ground_within = time;
}

// Where the marks of the motion have the feet, and what is there.
void CIKLimbsController::look_at_ground(IKinematics& K, const Fvector& up)
{
    IKinematicsAnimated* KA = K.dcast_PKinematicsAnimated();
    const bool marked = m_legs_blend && !KA->LL_GetMotionDef(m_legs_blend->motionID)->marks.empty();
    const bool by_height = !marked && m_step_height > -FLT_MAX;
    for (limb& leg : m_limbs)
    {
        leg.marks.update(KA, m_legs_blend, leg.number);
        leg.steps = leg.marks.step();
        leg.glued = leg.marks.glue();
        leg.contact = {};
        leg.lands = false;
        leg.ground_height = 0.f;
        leg.ground_within = limbs_settle;
        if (!is_free(K, leg))
            continue;
        if (by_height)
        {
            const limbs::Footing foot = footing(leg, leg.ankle);
            leg.steps = leg.glued = std::min({foot.toe.y, foot.heel.y, foot.side.y}) <= m_step_height;
        }
        if (m_near_enough && (marked || by_height))
            look_under(K, leg, up, marked);
    }
}

void CIKLimbsController::Update(const bool near_enough)
{
    m_near_enough = near_enough;
    // Whoever plays motions relies on the tracks of every frame, near or far.
    IKinematicsAnimated* KA = m_object->Visual()->dcast_PKinematicsAnimated();
    VERIFY(KA);
    KA->UpdateTracks();
#ifdef DEBUG
    if (ph_dbg_draw_mask1.test(phDbgIKOff))
        return;
    for (size_t i = 0; i < m_limbs.size(); ++i)
    {
        if (ph_dbg_draw_mask.test(phDbgDrawIKGoal))
            DBG_DrawMatrix(in_world(*m_object, m_goals[i]), 0.2f);
        const limbs::Contact& contact = m_limbs[i].contact;
        if (ph_dbg_draw_mask1.test(phDbgDrawIKCollision) && contact.touched)
            DBG_DrawLine(contact.point, Fvector().mad(contact.point, contact.normal, 0.2f), color_xrgb(255, 0, 0));
    }
#endif
}

void CIKLimbsController::Calculate(IKinematics& K)
{
    const float now = Device.fTimeGlobal;
    const bool first_of_frame = now != m_posed_at;
    const bool anew = now - m_posed_at > limbs_unseen + Device.fTimeDelta;
    const float passed = anew ? 0.f : now - m_posed_at;
    m_posed_at = now;

    for (limb& leg : m_limbs)
    {
        if (anew)
            leg.foot.forget();
        if (!is_free(K, leg))
            continue;
        leg.ankle = K.LL_GetTransform(leg.bones[part_foot]);
        leg.toe_bone = K.LL_GetTransform(leg.bones[part_toe]);
    }

    const Fvector up = up_of(*m_object);
    if (first_of_frame)
    {
        if (anew)
            m_course.reset(m_object->XFORM(), now);
        else
            m_course.follow(m_object->XFORM(), now);
        look_at_ground(K, up);
    }

    const Fmatrix to_model = Fmatrix().invert(m_object->XFORM());
    m_spans.clear();
    for (size_t i = 0; i < m_limbs.size(); ++i)
    {
        limb& leg = m_limbs[i];
        if (!is_free(K, leg))
            continue;
        if (anew)
            leg.rise.put(leg.ground_height);
        else
            leg.rise.follow(leg.ground_height, leg.ground_within, passed);
        Fmatrix ankle = in_world(*m_object, leg.ankle);
        ankle.c.mad(up, leg.rise.now());
        const Fmatrix goal = leg.foot.place({.motion = footing(leg, ankle), .contact = leg.contact, .up = up,
            .step = leg.steps, .glue = leg.glued, .passed = passed});
        m_goals[i].mul_43(to_model, goal);
        if (leg.foot.stands())
        {
            const Fvector& hip = K.LL_GetTransform(leg.bones[part_thigh]).c;
            m_spans.push_back(limbs::span_of(
                hip, m_goals[i].c, {0.f, 1.f, 0.f}, limbs::reach_of(leg.shape, hip.distance_to(leg.ankle.c))));
        }
    }

    // The body goes where the feet on the ground let it, and ahead of a step down in time for it.
    const bool stands = !m_spans.empty();
    const float held = limbs::body_offset(m_spans);
    float lands_in = FLT_MAX;
    for (const limb& leg : m_limbs)
    {
        if (!leg.lands || leg.foot.stands())
            continue;
        m_spans.push_back(leg.landing);
        lands_in = std::min(lands_in, leg.lands_in);
    }
    const float wanted = limbs::body_offset(m_spans);
    if (anew)
        m_body.put(held);
    else if (lands_in < FLT_MAX && (!stands || wanted < held))
        m_body.follow(wanted, lands_in, passed);
    else
        m_body.follow(held, _abs(held - m_body.now()) / limbs_body_speed, passed);

    if (const float offset = m_body.now(); _abs(offset) > EPS)
    {
        for (u16 bone = 0, count = K.LL_BoneCount(); bone < count; ++bone)
        {
            if (moves_freely(K, bone))
                K.LL_GetTransform(bone).c.y += offset;
        }
    }

    for (size_t i = 0; i < m_limbs.size(); ++i)
    {
        const limb& leg = m_limbs[i];
        if (!is_free(K, leg))
            continue;
        limbs::Contact ground = leg.contact;
        to_model.transform_tiny(ground.point);
        to_model.transform_dir(ground.normal);
        bend(K, leg, m_goals[i], leg.tip, ground);
    }
    hold_limbs(K, to_model);
}

void CIKLimbsController::IKVisualCallback(IKinematics* K)
{
#ifdef DEBUG
    if (ph_dbg_draw_mask1.test(phDbgIKOff))
        return;
#endif
    CGameObject* object = static_cast<CGameObject*>(K->GetUpdateCallbackParam());
    CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object);
    VERIFY(holder && holder->character_ik_controller());
    holder->character_ik_controller()->Calculate(*K);
}
