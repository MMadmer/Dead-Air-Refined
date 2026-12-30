#include "StdAfx.h"

#include "object/IKLimbsController.h"

#include "alife/ai_trace.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/GameObject.h"
#include "object/PHMovementControl.h"
#include "object/PhysicsShellHolder.h"
#include "Common/world/BodyFrame.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Animation/Gait.h"
#include "xrCore/Animation/Motion.hpp"
#include "xrEngine/EnnumerateVertices.h"

namespace
{
// The feet of a creature that was not drawn for longer begin anew.
constexpr float limbs_unseen = 0.25f;
constexpr float limbs_knee_range = 2.f * PI / 3.f; // of a joint without limits
// The limits of the stride: more would twist the hips out of the body, and four legs have no pelvis to turn with them.
constexpr float limbs_turn_of_two = 50.f * PI / 180.f, limbs_turn_of_more = 30.f * PI / 180.f;
constexpr float limbs_pelvis_share = 0.5f; // of the turn
// The feet.
constexpr float limbs_look_ahead = 1.5f; // seconds
constexpr float limbs_same_moment = 0.03f; // of a landing that is foreseen again
constexpr float limbs_settle = 0.2f; // of a foot whose next step is not known, seconds
constexpr float limbs_rise = 0.5f; // of such a foot with the ground under it, metres
constexpr float limbs_stays = 0.25f; // a foot that stands for longer may take a step of its own, seconds
constexpr float limbs_rests = 0.15f; // metres a second of a body that goes nowhere
constexpr float limbs_slow = 0.5f, limbs_slow_share = 0.3f; // of a foot that is put down: this and a share of the body's
constexpr float limbs_swift = 1.5f, limbs_swift_share = 1.1f; // and of one that no body drags so fast: it swings
constexpr float limbs_floor_under = 0.06f, limbs_floor_over = 0.04f, limbs_floor_near = 0.1f; // of a motion, metres
constexpr float limbs_floor_told = 1.f; // of the way to it, per second
constexpr float limbs_lands_soon = 1.f; // seconds
// The body.
constexpr float limbs_body_within = 0.214f; // seconds it takes to come over its feet
constexpr float limbs_aside_share = 0.3f, limbs_aside_most = 0.1f, limbs_aside_swings = 2.98f;
constexpr float limbs_aloft = 0.1f, limbs_aloft_speed = 0.3f; // seconds in the air and the speed up or down of a leap
// The legs: from this share of its length on one raises its heel, or its toe where it reaches ahead.
constexpr float limbs_stretched = 0.96f;
constexpr float limbs_heel_most = 50.f * PI / 180.f, limbs_toe_most = 20.f * PI / 180.f;
constexpr float limbs_out_of_reach = 0.03f; // metres
// The bones of a leg nobody has described.
constexpr u32 limbs_longest_chain = 12;
constexpr float limbs_foot_highest = 0.35f; // over the floor, of the height of its hip: more is a hand in the air
constexpr float limbs_sole_skin = 0.035f, limbs_sole_least = 0.05f; // of the length of the leg

const char* const limbs_of_a_biped[] = {
    "bip01_l_thigh,bip01_l_calf,bip01_l_foot,bip01_l_toe0",
    "bip01_r_thigh,bip01_r_calf,bip01_r_foot,bip01_r_toe0",
};
// The feet as the step manager calls them, in the order the legs have in a motion.
const char* const limbs_of_a_beast[] = {"front_left", "front_right", "back_right", "back_left"};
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

class all_vertices final : public SEnumVerticesCallback
{
public:
    void operator()(const Fvector& vertex) override { points.push_back(vertex); }

    xr_vector<Fvector> points;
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

bool is_named(IKinematics& K, const u16 bone, const std::initializer_list<const char*> words)
{
    const char* const name = K.LL_BoneName_dbg(bone);
    return name && std::ranges::any_of(words, [name](const char* const word) { return bool(strstr(name, word)); });
}

bool hangs_on(IKinematics& K, u16 bone, const u16 on)
{
    while (bone != BI_NONE && bone != on)
        bone = K.LL_GetData(bone).GetParentID();
    return bone == on;
}

// The bones the creature sets on the ground, by the names its steps are told with.
void read_feet(const CGameObject& object, IKinematics& K, u16 (&feet)[std::size(limbs_of_a_beast)])
{
    std::ranges::fill(feet, BI_NONE);
    const CInifile::Sect* names = nullptr;
    if (CInifile* const settings = K.LL_UserData(); settings && settings->section_exist("foot_bones"))
        names = &settings->r_section("foot_bones");
    else if (const char* const section = object.cNameSect().c_str(); pSettings->line_exist(section, "foot_bones"))
    {
        if (const char* const named = pSettings->r_string(section, "foot_bones"); pSettings->section_exist(named))
            names = &pSettings->r_section(named);
    }
    if (!names)
        return;
    for (const CInifile::Item& line : names->Data)
    {
        if (!line.first || !line.second)
            continue;
        for (size_t foot = 0; foot < std::size(limbs_of_a_beast); ++foot)
        {
            if (!xr_strcmp(line.first.c_str(), limbs_of_a_beast[foot]))
                feet[foot] = K.LL_BoneID(line.second);
        }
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

// The place in the world of a thing of the model, moved up.
Fmatrix raised(const CGameObject& object, const Fmatrix& place, const Fvector& up, const float by)
{
    Fmatrix there = in_world(object, place);
    there.c.mad(up, by);
    return there;
}

const Fvector model_up{0.f, 1.f, 0.f};
} // namespace

void CIKLimbsController::Create(CGameObject* O)
{
    VERIFY(O);
    m_object = O;
    IKinematics* K = smart_cast<IKinematics*>(O->Visual());
    VERIFY(K);

    Binds binds;
    K->LL_GetBindTransform(binds);
    find_legs(*K, binds);
    if (!m_limbs.empty())
    {
        find_hips(*K);
        tell_legs(*K);
    }
    m_goals.resize(m_limbs.size(), Fidentity);
    m_stances.reserve(m_limbs.size());

    // The legs bend before whatever else is hung on the pose sees it.
    O->add_visual_callback(IKVisualCallback);
    std::swap(O->visual_callbacks().front(), O->visual_callbacks().back());
}

// By the word of the model, by the names every person's bones have, or up from the bones its steps are told with.
void CIKLimbsController::find_legs(IKinematics& K, const Binds& binds)
{
    if (CInifile* const settings = K.LL_UserData(); settings && settings->section_exist("ik"))
    {
        if (settings->line_exist("ik", "step_height"))
            m_step_height = settings->r_float("ik", "step_height");
        for (u16 number = 0, count = settings->r_u16("ik", "num_limbs"); number < count; ++number)
            find_described(K, binds, number);
        return;
    }

    u16 feet[std::size(limbs_of_a_beast)];
    read_feet(*m_object, K, feet);
    const auto& [front_left, front_right, back_right, back_left] = feet;
    const bool on_four = std::ranges::find(feet, BI_NONE) == std::end(feet);
    if (!on_four && find_named(K, binds))
        return;
    if (!find_feet(K, binds, {front_left, front_right}))
        find_feet(K, binds, {back_left, back_right}); // the left one first, as in the marks of the people
    else if (back_right != BI_NONE && !find_feet(K, binds, {back_right, back_left}))
        m_limbs.clear(); // front legs alone say nothing of a body on four
}

bool CIKLimbsController::find_bones(IKinematics& K, const Binds& binds, const char* names, limb_bones& found)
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
    fill_bones(K, binds, found);
    return true;
}

void CIKLimbsController::fill_bones(IKinematics& K, const Binds& binds, limb_bones& found)
{
    for (int i = 0; i < parts; ++i)
    {
        const u16 next = i + 1 < parts ? found.bones[i + 1] : BI_NONE;
        if (next != found.bones[i])
            collect_bones(K.LL_GetData(found.bones[i]), next, found.carried[i]);
    }

    const limbs::Joints bind{
        binds[found.bones[part_thigh]], binds[found.bones[part_calf]], binds[found.bones[part_foot]]};
    Fvector hinge = limbs::shape_of(bind, 0.f).hinge;
    bind.hip.transform_dir(hinge);
    Fmatrix().invert(bind.knee).transform_dir(hinge);
    found.shape = limbs::shape_of(bind, knee_range(K.LL_GetData(found.bones[part_calf]), hinge));
}

// The leg of a beast is all that lies between its foot and the bone both legs of the pair hang on: at its top there may be
// a shoulder, which stays, and over its foot a second heel, which goes with the calf.
bool CIKLimbsController::climb_bones(
    IKinematics& K, const Binds& binds, const u16 lowest, const u16 other, limb_bones& found)
{
    svector<u16, limbs_longest_chain> chain;
    for (u16 bone = lowest; bone != BI_NONE && !hangs_on(K, other, bone); bone = K.LL_GetData(bone).GetParentID())
    {
        if (chain.size() == limbs_longest_chain)
            return false;
        chain.push_back(bone);
    }

    const bool by_toe = is_named(K, lowest, {"toe", "finger"});
    const CBoneData& end = K.LL_GetData(lowest);
    const u32 foot = by_toe ? 1 : 0;
    u32 top = chain.size();
    if (top > foot + 3 && is_named(K, chain[top - 1], {"clavicle", "shoulder", "sholder", "scapula"}))
        --top;
    if (top < foot + 3)
        return false;
    found.bones[part_thigh] = chain[top - 1];
    found.bones[part_calf] = chain[top - 2];
    found.bones[part_foot] = chain[foot];
    found.bones[part_toe] = !by_toe && end.children.size() == 1 ? end.children.front()->GetSelfID() : lowest;

    const float hip = binds[found.bones[part_thigh]].c.y;
    // What does not lie ahead of the ankle is no toe to roll over.
    if (binds[found.bones[part_toe]].c.z - binds[found.bones[part_foot]].c.z < -0.1f * hip)
        found.bones[part_toe] = found.bones[part_foot];
    return binds[lowest].c.y < limbs_foot_highest * hip;
}

bool CIKLimbsController::find_feet(IKinematics& K, const Binds& binds, const u16 (&feet)[2])
{
    if (feet[0] == BI_NONE || feet[1] == BI_NONE)
        return false;
    limb pair[2]{};
    for (int side = 0; side < 2; ++side)
    {
        if (!climb_bones(K, binds, feet[side], feet[1 - side], pair[side]))
            return false;
    }
    for (limb& leg : pair)
    {
        fill_bones(K, binds, leg);
        leg.number = u16(m_limbs.size());
        measure_low_sole(K, binds, leg);
        m_limbs.push_back(std::move(leg));
    }
    return true;
}

bool CIKLimbsController::find_named(IKinematics& K, const Binds& binds)
{
    limb pair[std::size(limbs_of_a_biped)]{};
    for (u16 number = 0; number < std::size(pair); ++number)
    {
        if (!find_bones(K, binds, limbs_of_a_biped[number], pair[number]))
            return false;
    }
    for (u16 number = 0; number < std::size(pair); ++number)
    {
        limb& leg = pair[number];
        leg.number = number;
        // The feet of the people lie by their own axes; other skeletons have the same names for bones that lie otherwise.
        const Fmatrix& foot = binds[leg.bones[part_foot]];
        if (foot.i.y < -0.9f && foot.k.z > 0.5f)
            measure_sole(K, binds, leg, false, {1.f, 0.f, 0.f}, {0.f, 0.f, 1.f});
        else
            measure_low_sole(K, binds, leg);
        m_limbs.push_back(std::move(leg));
    }
    return true;
}

void CIKLimbsController::find_described(IKinematics& K, const Binds& binds, const u16 number)
{
    CInifile& settings = *K.LL_UserData();
    string64 section;
    xr_sprintf(section, "ik_limb%u", number);
    const bool described = settings.section_exist(section);
    if (!described && number >= std::size(limbs_of_a_biped))
    {
        Msg("! %s: [ik] num_limbs counts a limb of [%s], and there is none", m_object->cNameVisual().c_str(), section);
        return;
    }

    limb found{};
    if (!find_bones(K, binds, described ? settings.r_string(section, "bones") : limbs_of_a_biped[number], found))
    {
        if (described)
            Msg("! %s: [%s] names bones the model has not", m_object->cNameVisual().c_str(), section);
        return;
    }
    found.number = number;

    Fvector normal{1.f, 0.f, 0.f}, direction{0.f, 0.f, 1.f};
    bool by_toe = false;
    if (described)
    {
        by_toe = settings.line_exist(section, "align_toe") && settings.r_bool(section, "align_toe");
        if (settings.line_exist(section, "foot_normal"))
            normal = settings.r_fvector3(section, "foot_normal");
        if (settings.line_exist(section, "foot_direction"))
            direction = settings.r_fvector3(section, "foot_direction");
    }
    measure_sole(K, binds, found, by_toe, normal, direction);
    m_limbs.push_back(std::move(found));
}

// The normal leads out of the sole and the direction to the toe, in the space of the toe or of the foot.
void CIKLimbsController::measure_sole(
    IKinematics& K, const Binds& binds, limb& leg, const bool by_toe, Fvector normal, Fvector direction)
{
    const u16 foot_bone = leg.bones[part_foot], toe_bone = leg.bones[part_toe];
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
    leg.sole = tip.distance_to(leg.heel);
    leg.height = std::max(0.f, tip.dotproduct(normal));
    Fmatrix().invert(toe_in_foot).transform_tiny(leg.tip, tip);
}

// Of a foot nobody has described: the lowest of its skin, down and ahead as the model is bound.
void CIKLimbsController::measure_low_sole(IKinematics& K, const Binds& binds, limb& leg)
{
    const Fmatrix &foot = binds[leg.bones[part_foot]], &toe = binds[leg.bones[part_toe]];
    all_vertices skin;
    const auto take = [&](const u16 bone) { K.EnumBoneVertices(skin, bone); };
    take(leg.bones[part_foot]);
    if (leg.bones[part_toe] != leg.bones[part_foot])
        take(leg.bones[part_toe]);
    for (const part own : {part_foot, part_toe})
        std::ranges::for_each(leg.carried[own], take);
    if (skin.points.empty())
        skin.points = {foot.c, toe.c};

    const float length = leg.shape.length();
    Fvector ahead{toe.c.x - foot.c.x, 0.f, toe.c.z - foot.c.z};
    if (const float way = ahead.magnitude(); way > 0.02f * length && ahead.z > 0.3f * way)
        ahead.mul(1.f / way);
    else
        ahead = {0.f, 0.f, 1.f};

    float lowest = FLT_MAX;
    for (const Fvector& point : skin.points)
        lowest = std::min(lowest, point.y);
    Fvector tip = skin.points.front(), heel = tip;
    float farthest = -FLT_MAX, nearest = FLT_MAX;
    for (const Fvector& point : skin.points)
    {
        if (point.y > lowest + limbs_sole_skin * length)
            continue;
        const float way = point.dotproduct(ahead);
        if (way > farthest)
        {
            farthest = way;
            tip = point;
        }
        if (way < nearest)
        {
            nearest = way;
            heel = point;
        }
    }
    tip.y = heel.y = lowest;
    if (farthest - nearest < limbs_sole_least * length)
        heel.mad(tip, ahead, -limbs_sole_least * length);
    leg.sole = tip.distance_to(heel);
    leg.height = std::max(0.f, foot.c.y - lowest);
    Fvector side = Fvector().lerp(tip, heel, 0.5f);
    side.mad(Fvector().crossproduct(model_up, ahead), 0.4f * leg.sole);

    const Fmatrix to_foot = Fmatrix().invert(foot);
    Fmatrix().invert(toe).transform_tiny(leg.tip, tip);
    to_foot.transform_tiny(leg.heel, heel);
    to_foot.transform_tiny(leg.side, side);
}

// The pelvis of who goes on two legs turns with them, and the spine over it turns back.
void CIKLimbsController::find_hips(IKinematics& K)
{
    const u16 one = m_limbs.back().bones[part_thigh];
    const u16 other = m_limbs[m_limbs.size() > 1 ? m_limbs.size() - 2 : 0].bones[part_thigh];
    m_pelvis = K.LL_GetData(one).GetParentID();
    while (m_pelvis != BI_NONE && !hangs_on(K, other, m_pelvis))
        m_pelvis = K.LL_GetData(m_pelvis).GetParentID();
    if (m_pelvis == BI_NONE || m_limbs.size() != 2 || one == other)
        return;

    // The spine is what most of the body hangs on.
    const auto heaviest = [&](const u16 bone)
    {
        u16 found = BI_NONE;
        size_t most = 0;
        for (const CBoneData* const child : K.LL_GetData(bone).children)
        {
            const u16 id = child->GetSelfID();
            if (hangs_on(K, one, id) || hangs_on(K, other, id))
                continue;
            xr_vector<u16> under;
            collect_bones(*child, BI_NONE, under);
            if (under.size() > most)
            {
                most = under.size();
                found = id;
            }
        }
        return found;
    };
    const u16 lowest = heaviest(m_pelvis);
    if (lowest == BI_NONE)
        return;
    m_spine.push_back(lowest);
    if (const u16 next = heaviest(lowest); next != BI_NONE)
        m_spine.push_back(next);
    m_hips.push_back(m_pelvis);
    collect_bones(K.LL_GetData(m_pelvis), lowest, m_hips);
}

void CIKLimbsController::tell_legs(IKinematics& K)
{
    IKinematicsAnimated* const animated = K.dcast_PKinematicsAnimated();
    if (!animated)
        return;
    gait::Legs told;
    for (const limb& leg : m_limbs)
    {
        if (told.legs.size() == gait::most_feet)
            break;
        told.legs.push_back({.thigh = leg.bones[part_thigh], .calf = leg.bones[part_calf], .foot = leg.bones[part_foot],
            .toe = leg.bones[part_toe], .tip = leg.tip, .heel = leg.heel, .side = leg.side});
        told.length = std::max(told.length, leg.shape.length() + leg.height);
    }
    told.root = K.LL_GetBoneRoot();
    told.pelvis = m_pelvis;
    animated->LL_TellLegs(std::move(told));

    const CPartition& motions = animated->partitions();
    for (u16 part = 0; part < MAX_PARTS && m_legs_part == BI_NONE; ++part)
    {
        if (std::ranges::contains(motions.part(part).bones, u32(m_limbs.front().bones[part_thigh])))
            m_legs_part = part;
    }
}

void CIKLimbsController::Destroy(CGameObject* O)
{
    O->remove_visual_callback(IKVisualCallback);
    m_limbs.clear();
}

void CIKLimbsController::Hold(const LimbHolds& holds)
{
    m_holds = holds;
    if (!holds.held || m_holding_known)
        return;
    m_holding_known = true;
    IKinematics& K = *m_object->Visual()->dcast_PKinematics();
    Binds binds;
    K.LL_GetBindTransform(binds);
    for (u8 i = 0; i < LimbHolds::Limbs; ++i)
    {
        holding_limb found{};
        found.which = LimbHolds::Limb(i);
        if (find_bones(K, binds, limbs_that_hold[i], found))
            m_holding.push_back(std::move(found));
    }
}

bool CIKLimbsController::is_free(IKinematics& K, const limb_bones& limb)
{
    return std::all_of(limb.bones, limb.bones + parts, [&K](const u16 bone) { return moves_freely(K, bone); });
}

bool CIKLimbsController::is_held(const limb_bones& limb) const
{
    return m_holds.held && std::ranges::any_of(m_holding, [&](const holding_limb& holding) {
        return (m_holds.held & (1 << holding.which)) && holding.bones[part_foot] == limb.bones[part_foot];
    });
}

// The foot, or the hand, comes to the goal in the space of the model, the toe with it and out of the ground, and what
// hangs on the bones goes with them. Returns how far from the goal it is left.
float CIKLimbsController::bend(
    IKinematics& K, const limb_bones& limb, const Fmatrix& goal, const Fvector& toe_tip, const limbs::Contact& ground)
{
    Fmatrix* const bones[] = {&K.LL_GetTransform(limb.bones[part_thigh]), &K.LL_GetTransform(limb.bones[part_calf]),
        &K.LL_GetTransform(limb.bones[part_foot]), &K.LL_GetTransform(limb.bones[part_toe])};
    const Fmatrix before[] = {*bones[part_thigh], *bones[part_calf], *bones[part_foot], *bones[part_toe]};
    const Fmatrix& ankle = before[part_foot];
    float left = 0.f;
    if (!ankle.c.similar(goal.c, EPS) || !ankle.i.similar(goal.i, EPS) || !ankle.j.similar(goal.j, EPS))
    {
        limbs::Joints joints{before[part_thigh], before[part_calf], before[part_foot]};
        left = limbs::reach(joints, limb.shape, goal);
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
    return left;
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
            if (m_holds.led & bit)
            {
                const Fmatrix& calf = K.LL_GetTransform(limb.bones[part_calf]);
                const Fmatrix on = Fmatrix().mul_43(Fmatrix().invert(calf), K.LL_GetTransform(limb.bones[part_foot]));
                limbs::Joints joints{K.LL_GetTransform(limb.bones[part_thigh]), calf, K.LL_GetTransform(limb.bones[part_foot])};
                limbs::reach(joints, limb.shape, goal);
                goal.mul_43(joints.knee, on);
                goal.c = there;
            }
        }
        if (m_holds.weight < 1.f)
        {
            const Fmatrix wanted = goal;
            goal = K.LL_GetTransform(limb.bones[part_foot]);
            poses::blend(goal, wanted, m_holds.weight);
        }
        bend(K, limb, goal, {}, {});
    }
}

// The foot with its ankle there, as the motions have the one to the other.
limbs::Footing CIKLimbsController::footing(const limb& leg, const Fmatrix& ankle)
{
    limbs::Footing foot{.ankle = ankle};
    Fmatrix().mul_43(Fmatrix().invert(leg.ankle), leg.toe_bone).transform_tiny(foot.toe, leg.tip);
    ankle.transform_tiny(foot.toe);
    ankle.transform_tiny(foot.heel, leg.heel);
    ankle.transform_tiny(foot.side, leg.side);
    return foot;
}

// Lengths here are those of a leg of 0.9 metres.
float CIKLimbsController::leg_scale(const limb& leg) { return (leg.shape.length() + leg.height) / 0.9f; }

void CIKLimbsController::Update(const bool near_enough)
{
    m_near_enough = near_enough;
    // Whoever plays motions relies on the tracks of every frame, near or far.
    IKinematicsAnimated* KA = m_object->Visual()->dcast_PKinematicsAnimated();
    VERIFY(KA);
    KA->UpdateTracks();
    m_lead.follow(*KA, m_legs_part);
    m_led_at = Device.fTimeGlobal;
    look_at_character();
}

// Whether the body leaps or falls, or hangs on a ladder: then its feet stand on nothing.
void CIKLimbsController::look_at_character()
{
    const float now = Device.fTimeGlobal;
    m_borne = {};
    CPhysicsShellHolder* const holder = m_object->cast_physics_shell_holder();
    CCharacterPhysicsSupport* const support = holder ? holder->character_physics_support() : nullptr;
    CPHMovementControl* const movement = support ? support->movement() : nullptr;
    if (!movement || !movement->CharacterExist() || !movement->IsCharacterEnabled())
    {
        m_flies = false;
        m_on_ground_at = now;
        return;
    }
    const BodyFrame& frame = movement->Frame();
    const Fvector up = up_of(*m_object);
    m_borne = frame.support_velocity;
    if (frame.support == SupportKind::Surface && frame.support_normal.dotproduct(up) < 0.5f)
        m_flies = true;
    else if (movement->Environment() != CPHMovementControl::peInAir)
    {
        m_flies = false;
        m_on_ground_at = now;
    }
    else if (now - m_on_ground_at > limbs_aloft && _abs(m_course.velocity().dotproduct(up)) > limbs_aloft_speed)
        m_flies = true;
}

// A motion that is no longer followed says nothing of the feet: so it is with who dies.
bool CIKLimbsController::leads(const float now) const { return now - m_led_at <= limbs_unseen + Device.fTimeDelta; }

// The way the body goes over the ground, and the steps that fit it.
void CIKLimbsController::follow_body(
    const Fmatrix& to_model, const Fvector& up, const float now, const float passed, const bool anew)
{
    if (anew)
    {
        m_course.reset(m_object->XFORM(), now);
        m_strides = false;
        for (limb& leg : m_limbs)
        {
            leg.foot.forget();
            leg.swings = {};
            leg.floor = 0.f;
            leg.out_of_reach = leg.stood = false;
        }
    }
    else if (const float stair = m_course.follow(m_object->XFORM(), up, now); stair != 0.f &&
             std::ranges::any_of(m_limbs, [](const limb& leg) { return leg.foot.stands(); }))
    {
        // The body was put onto a stair at one go. It is shown to come there by its legs.
        m_body.shift(-stair);
        for (limb& leg : m_limbs)
            leg.rise.shift(-stair);
    }

    limbs::Stride wanted;
    if (m_course.known() && !m_flies && leads(now))
    {
        Fvector body;
        to_model.transform_dir(body, Fvector().sub(m_course.velocity(), m_borne));
        wanted = limbs::stride_of(
            m_lead.goes(), body, model_up, m_limbs.size() > 2 ? limbs_turn_of_more : limbs_turn_of_two);
    }
    if (m_strides)
        m_stride.follow(wanted, passed);
    else
        m_stride = wanted;
    m_strides = m_course.known();
}

// The pelvis takes a part of the turn of the stride with the legs on it, and the spine turns back over it: all above it,
// the arms and what they hold, stays where the motions have it.
void CIKLimbsController::turn_hips(IKinematics& K)
{
    m_hips_turn = 0.f;
    m_hips_by = Fidentity;
    if (m_hips.empty() || _abs(m_stride.turn) < EPS || !moves_freely(K, m_pelvis) ||
        !std::ranges::all_of(m_limbs, &limb::loose))
        return;
    m_hips_turn = limbs_pelvis_share * m_stride.turn;
    m_hips_by = limbs::turn_about(K.LL_GetTransform(m_spine[0]).c, model_up, m_hips_turn);
    for (const u16 bone : m_hips)
    {
        if (moves_freely(K, bone))
            K.LL_GetTransform(bone).mulA_43(m_hips_by);
    }
    for (u32 i = 0; i < m_spine.size(); ++i)
    {
        if (!moves_freely(K, m_spine[i]))
            continue;
        Fmatrix& bone = K.LL_GetTransform(m_spine[i]);
        const float share = 1.f - float(i + 1) / float(m_spine.size() + 1);
        bone.mulA_43(limbs::turn_about(bone.c, model_up, share * m_hips_turn));
    }
}

// Where the stride has the ankle of the motion.
Fmatrix CIKLimbsController::stepped(const Fvector& hip, const Fmatrix& ankle) const
{
    Fmatrix there = ankle;
    there.c = limbs::stepped(m_stride, hip, ankle.c, model_up, m_hips_turn);
    return there;
}

void CIKLimbsController::read_legs(IKinematics& K)
{
    for (limb& leg : m_limbs)
        leg.loose = is_free(K, leg) && !is_held(leg);
    turn_hips(K);
    for (limb& leg : m_limbs)
    {
        if (!leg.loose)
            continue;
        const Fmatrix& ankle = K.LL_GetTransform(leg.bones[part_foot]);
        leg.hip = K.LL_GetTransform(leg.bones[part_thigh]).c;
        leg.length = leg.hip.distance_to(ankle.c);
        leg.ankle = stepped(leg.hip, ankle);
        leg.toe_bone = K.LL_GetTransform(leg.bones[part_toe]);
        leg.toe_bone.c.add(Fvector().sub(leg.ankle.c, ankle.c));
    }
}

// Where a foot in the air will come down if the body goes on as it goes, and what that will ask of the body.
void CIKLimbsController::look_ahead(IKinematics& K, limb& leg, const u32 place, const Fvector& up, const float now)
{
    const float time = m_lead.lands_in(leg.number, place);
    if (time < 0.f || time > limbs_look_ahead)
        return;
    // The pose the motion will have then is one for the whole way of the foot.
    if (!(leg.swings == m_lead.motion()) || _abs(now + time - leg.comes_down) > limbs_same_moment)
    {
        Fmatrix hip;
        K.Bone_GetAnimPos(hip, leg.bones[part_thigh], u8(-1), false, {}, time);
        K.Bone_GetAnimPos(leg.landing_ankle, leg.bones[part_foot], u8(-1), false, {}, time);
        leg.landing_hip = hip.c;
        leg.swings = m_lead.motion();
        leg.comes_down = now + time;
    }

    Fvector hip;
    m_hips_by.transform_tiny(hip, leg.landing_hip);
    Fmatrix ankle = Fmatrix().mul_43(m_hips_by, leg.landing_ankle);
    const float length = hip.distance_to(ankle.c);
    ankle = stepped(hip, ankle);
    const Fmatrix body = m_course.after(time);
    body.transform_tiny(hip);
    ankle.mulA_43(body);
    const limbs::Footing foot = footing(leg, ankle);
    const limbs::Contact& ground = leg.ahead.under(foot, up, *m_object, limb_ground::Asks::Foresees);
    if (!ground.touched)
        return;
    const Fvector lands = limbs::lay(foot, ground, up, limbs::Lay::Stand).c;
    leg.lands = true;
    leg.lands_in = time;
    leg.landing = limbs::stance_of(hip, ankle.c, lands, up, leg.shape, length, leg.sole);
    leg.ground_height = Fvector().sub(lands, ankle.c).dotproduct(up);
    leg.ground_within = time;
}

// Which feet the motion has on the ground, and what is there.
void CIKLimbsController::look_at_ground(IKinematics& K, const Fvector& up, const float now, const float passed)
{
    const bool stands_on = m_near_enough && !m_flies && leads(now);
    const bool by_height = !m_lead.marked() && m_step_height > -FLT_MAX;
    for (u32 place = 0; place < m_limbs.size(); ++place)
    {
        limb& leg = m_limbs[place];
        leg.steps = leg.stays = leg.lands = false;
        leg.contact = {};
        leg.lift = 0.f;
        leg.ground_height = 0.f;
        leg.ground_within = limbs_settle;
        if (!leg.loose || !stands_on || !(by_height || m_lead.known()))
            continue;

        const limbs::Footing in_model = footing(leg, leg.ankle);
        const float sole = std::min({in_model.toe.y, in_model.heel.y, in_model.side.y});
        leg.steps = by_height ? sole <= m_step_height : m_lead.stands(leg.number, place);
        leg.stays = leg.steps && (by_height || m_lead.stands(leg.number, place, limbs_stays));
        // Not every motion has its soles at the floor of the model.
        const float scale = leg_scale(leg);
        if (leg.steps && sole < leg.floor + limbs_floor_near * scale)
        {
            leg.floor += (sole - leg.floor) * (sole < leg.floor ? 1.f : springs::share(limbs_floor_told, passed));
            clamp(leg.floor, -limbs_floor_under * scale, limbs_floor_over * scale);
        }
        leg.lift = sole - leg.floor;

        const limbs::Footing foot = footing(leg, in_world(*m_object, leg.ankle));
        const Fmatrix shown = raised(*m_object, leg.ankle, up, leg.rise.now());
        const limb_ground::Asks asks = leg.foot.steps() ? limb_ground::Asks::Foresees :
            leg.foot.holds() || leg.steps               ? limb_ground::Asks::Stands :
                                                          limb_ground::Asks::Passes;
        leg.contact = leg.below.under(leg.foot.asks_at(foot.at(shown), up), up, *m_object, asks, &leg.ahead);
        if (leg.contact.touched)
        {
            leg.ground_height = leg.steps ?
                Fvector().sub(limbs::lay(foot, leg.contact, up, limbs::Lay::Stand).c, foot.ankle.c).dotproduct(up) :
                ground_over_floor(leg.contact, foot.ankle.c, m_object->XFORM().c, up);
        }
        if (!leg.steps)
            look_ahead(K, leg, place, up, now);
    }
}

// The feet between their motions and the ground: m_goals.
void CIKLimbsController::place_feet(const Fvector& up, const Fmatrix& to_model, const float passed, const bool anew)
{
    Fvector body = Fvector().sub(m_course.velocity(), m_borne);
    body.mad(up, -body.dotproduct(up));
    const float pace = body.magnitude();
    // One foot at a time comes after a body that turns on the spot, and only while all the others stand.
    const limb* strained = nullptr;
    u32 loose = 0;
    for (const limb& leg : m_limbs)
    {
        if (!leg.loose)
            continue;
        ++loose;
        if (!strained || leg.foot.strain() > strained->foot.strain())
            strained = &leg;
    }
    // One in the air that its motion does not bring down soon, or that has no ground under it, is not waited for.
    const auto on_their_way = [this](const limb& but)
    {
        return u32(std::ranges::count_if(m_limbs, [&but](const limb& leg) {
            return &leg != &but && leg.loose &&
                (leg.foot.steps() || (!leg.foot.stands() && leg.lands && leg.lands_in < limbs_lands_soon));
        }));
    };

    for (size_t i = 0; i < m_limbs.size(); ++i)
    {
        limb& leg = m_limbs[i];
        if (!leg.loose)
        {
            leg.foot.forget();
            continue;
        }
        if (anew)
            leg.rise.put(leg.ground_height);
        else
            leg.rise.follow(leg.ground_height, leg.ground_within, passed);
        const u32 others = on_their_way(leg);
        const Fmatrix goal = leg.foot.place({
            .motion = footing(leg, raised(*m_object, leg.ankle, up, leg.rise.now())),
            .contact = leg.contact,
            .up = up,
            .lift = leg.lift,
            .leg = leg.shape.length() + leg.height,
            .step = leg.steps,
            .stays = leg.stays,
            .rests = pace < limbs_rests,
            .may_step = !others && &leg == strained,
            .may_leave = 2 * others < loose,
            .out_of_reach = leg.out_of_reach,
            .slow = limbs_slow + limbs_slow_share * pace,
            .swift = pace < limbs_rests ? FLT_MAX : limbs_swift + limbs_swift_share * pace,
            .passed = passed,
        });
        m_goals[i].mul_43(to_model, goal);
    }
}

// The body goes where the feet on the ground let it, ahead of a step down in time for it, and a little aside to them.
void CIKLimbsController::move_body(IKinematics& K, const Fmatrix& to_model, const float passed, const bool anew)
{
    m_stances.clear();
    Fvector aside{};
    u32 standing = 0;
    for (size_t i = 0; i < m_limbs.size(); ++i)
    {
        const limb& leg = m_limbs[i];
        if (!leg.loose || !(leg.foot.stands() || leg.foot.steps()))
            continue;
        Fvector goal = m_goals[i].c;
        if (leg.foot.steps())
            to_model.transform_tiny(goal, leg.foot.lands().c);
        else
        {
            aside.add(Fvector().sub(goal, leg.ankle.c));
            ++standing;
        }
        m_stances.push_back(limbs::stance_of(leg.hip, leg.ankle.c, goal, model_up, leg.shape, leg.length, leg.sole));
    }
    const bool stands = !m_stances.empty();
    const float held = limbs::body_offset(m_stances);
    float lands_in = FLT_MAX;
    for (const limb& leg : m_limbs)
    {
        if (!leg.loose || !leg.lands || leg.foot.stands() || leg.foot.steps())
            continue;
        m_stances.push_back(leg.landing);
        lands_in = std::min(lands_in, leg.lands_in);
    }
    const float wanted = limbs::body_offset(m_stances);

    aside.y = 0.f;
    if (standing)
        aside.mul(limbs_aside_share / float(standing));
    if (const float way = aside.magnitude(); way > limbs_aside_most)
        aside.mul(limbs_aside_most / way);
    if (anew)
    {
        m_body.put(held);
        m_aside = {.value = aside};
    }
    else
    {
        if (lands_in < FLT_MAX && (!stands || wanted < held))
            m_body.follow(wanted, lands_in, passed);
        else
            m_body.follow(held, limbs_body_within, passed);
        springs::swing(m_aside, aside, limbs_aside_swings, 1.f, passed);
    }

    const Fvector offset{m_aside.value.x, m_body.now(), m_aside.value.z};
    if (offset.magnitude() <= EPS)
        return;
    for (u16 bone = 0, count = K.LL_BoneCount(); bone < count; ++bone)
    {
        if (moves_freely(K, bone))
            K.LL_GetTransform(bone).c.add(offset);
    }
}

void CIKLimbsController::bend_leg(IKinematics& K, limb& leg, Fmatrix goal, const Fmatrix& to_model)
{
    limbs::Contact ground = leg.contact;
    to_model.transform_tiny(ground.point);
    to_model.transform_dir(ground.normal);
    if (leg.foot.stands())
    {
        // Before the knee is straight a leg behind the body rises on its ball, and one ahead of it on its heel.
        const limbs::Footing sole = footing(leg, leg.ankle).at(goal);
        const Fvector& hip = K.LL_GetTransform(leg.bones[part_thigh]).c;
        const bool ahead = Fvector().sub(goal.c, hip).dotproduct(Fvector().sub(sole.toe, sole.heel)) > 0.f;
        Fvector about = ahead ? sole.heel : sole.toe;
        if (!ahead && leg.bones[part_toe] != leg.bones[part_foot])
            Fmatrix().mul_43(goal, Fmatrix().invert(leg.ankle)).transform_tiny(about, leg.toe_bone.c);
        limbs::raise_heel(goal, about, hip, std::max(limbs_stretched * leg.shape.length(), leg.length),
            ahead ? limbs_toe_most : limbs_heel_most);
    }
    const float left = bend(K, leg, goal, leg.tip, ground);
    leg.out_of_reach = leg.foot.holds() && left > limbs_out_of_reach;
}

// How far each foot slid while it stood, as it is shown, when it is let go.
void CIKLimbsController::tell_falls(IKinematics& K, const float passed)
{
    const Fvector up = up_of(*m_object);
    for (size_t i = 0; i < m_limbs.size(); ++i)
    {
        limb& leg = m_limbs[i];
        const bool stands = leg.loose && leg.foot.stands() && leg.contact.touched;
        if (leg.stood && (!stands || leg.stood_on != leg.contact.ground))
        {
            AiTrace::put(AiTrace::Event::Footfall, m_object->ID(), u32(1000.f * leg.slid), u32(1000.f * leg.stood_for),
                0, u8(i));
            leg.stood = false;
        }
        if (!stands)
            continue;
        Fvector tip;
        in_world(*m_object, K.LL_GetTransform(leg.bones[part_toe])).transform_tiny(tip, leg.tip);
        if (!leg.stood)
        {
            Fmatrix().invert(leg.contact.ground_place).transform_tiny(leg.stood_at, tip);
            leg.stood = true;
            leg.stood_on = leg.contact.ground;
            leg.slid = leg.stood_for = 0.f;
            continue;
        }
        Fvector from;
        leg.contact.ground_place.transform_tiny(from, leg.stood_at);
        Fvector way = Fvector().sub(tip, from);
        way.mad(up, -way.dotproduct(up));
        leg.slid = std::max(leg.slid, way.magnitude());
        leg.stood_for += passed;
    }
}

void CIKLimbsController::Calculate(IKinematics& K)
{
    if (m_limbs.empty() && !m_holds.held)
        return;
    const float now = Device.fTimeGlobal;
    const bool first_of_frame = now != m_posed_at;
    const bool anew = now - m_posed_at > limbs_unseen + Device.fTimeDelta;
    const float passed = anew ? 0.f : now - m_posed_at;
    m_posed_at = now;

    const Fvector up = up_of(*m_object);
    const Fmatrix to_model = Fmatrix().invert(m_object->XFORM());
    if (first_of_frame)
        follow_body(to_model, up, now, passed, anew);
    read_legs(K);
    if (first_of_frame)
        look_at_ground(K, up, now, passed);
    place_feet(up, to_model, passed, anew);
    move_body(K, to_model, passed, anew);
    for (size_t i = 0; i < m_limbs.size(); ++i)
    {
        if (m_limbs[i].loose)
            bend_leg(K, m_limbs[i], m_goals[i], to_model);
    }
    hold_limbs(K, to_model);
    if (first_of_frame && AiTrace::tracing())
        tell_falls(K, passed);
}

void CIKLimbsController::IKVisualCallback(IKinematics* K)
{
    CGameObject* object = static_cast<CGameObject*>(K->GetUpdateCallbackParam());
    CPhysicsShellHolder* holder = smart_cast<CPhysicsShellHolder*>(object);
    VERIFY(holder && holder->character_ik_controller());
    holder->character_ik_controller()->Calculate(*K);
}
