// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/gore.h"

#include "base/alife_space.h"
#include "base/Hit.h"
#include "object/struck_body.h"
#include "object/entity_alive.h"
#include "object/Level.h"
#include "object/ParticlesObject.h"
#include "object/PhysicsShellHolder.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrEngine/device.h"
#include "xrEngine/EffectStage.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrPhysics/PhysicsShell.h"

#include <algorithm>
#include <numbers>
#include <ranges>

int g_gore = 1;

namespace gore
{
namespace
{
constexpr pcstr SECTION = "gore";

// configs\engine\gore.ltx; a line of a module in [gore] goes before these.
struct SilentRules
{
    Rules rules;

    void Read(const Tuning::Section& in)
    {
        in(rules.strength, "strength");
        in(rules.heaviest, "heaviest");
        in(rules.memory, "memory", 0.01f);
        in(rules.blast_reach, "blast_reach", 0.01f);
        in(rules.bleeds, "bleeds");
        in(rules.pieces, "pieces");
        in(rules.stab_bleeds, "stab_bleeds");
    }
};
const Tuning::Table<SilentRules> g_silent_rules{"engine_gore"};

struct Blood
{
    float arm, size_least, size_most, finger;
    Fvector2 pool_size, mark_size, drop_size;
    u32 marks, marks_small, drops, drops_small;
    float marks_aside, drops_aside;
    u32 stains, stains_small;
    float stain_from, stain_off, stain_aside, stain_size, stain_less;
    Fvector2 stain_spread;
    Fvector2 drips_every;
    float drips_least;
    float at_rest, pools_from;
    Fvector2 pool_under;
    float mark_chance, mark_aside, mark_least;
    Fvector2 mark_under;
    float mark_fresh;
    float lands_above, drop_under, pools_apart;

    void Read(const Tuning::Section& in)
    {
        in(arm, "arm", EPS_L);
        in(size_least, "size_least");
        in(size_most, "size_most", size_least);
        in(finger, "finger");
        in(pool_size, "pool_size");
        in(marks, "marks");
        in(marks_small, "marks_small");
        in(marks_aside, "marks_aside");
        in(mark_size, "mark_size");
        in(drops, "drops");
        in(drops_small, "drops_small");
        in(drops_aside, "drops_aside");
        in(drop_size, "drop_size");
        in(stains, "stains");
        in(stains_small, "stains_small");
        in(stain_from, "stain_from");
        in(stain_off, "stain_off");
        in(stain_aside, "stain_aside");
        in(stain_size, "stain_size");
        in(stain_less, "stain_less");
        in(stain_spread, "stain_spread");
        in(drips_every, "drips_every");
        in(drips_least, "drips_least", EPS_L);
        in(at_rest, "at_rest");
        in(pools_from, "pools_from");
        in(pool_under, "pool_under");
        in(mark_chance, "mark_chance");
        in(mark_aside, "mark_aside");
        in(mark_least, "mark_least");
        in(mark_under, "mark_under");
        in(mark_fresh, "mark_fresh");
        in(lands_above, "lands_above");
        in(drop_under, "drop_under");
        in(pools_apart, "pools_apart");
    }
};
const Tuning::Table<Blood> g_blood{"engine_gore_blood"};

float roll_of(const Fvector2& between) { return ::Random.randF(between.x, between.y); }

float sq(const float value) { return value * value; }

void read_list(const CInifile& settings, pcstr key, xr_vector<shared_str>& list)
{
    if (!settings.line_exist(SECTION, key))
        return;
    list.clear();
    const pcstr text = settings.r_string(SECTION, key);
    string256 item;
    for (int i = 0, count = text ? _GetItemCount(text) : 0; i < count; ++i)
        if (*_GetItem(text, i, item))
            list.emplace_back(item);
}

constexpr float cm2 = 1.0e4f * std::numbers::pi_v<float>;

// Across the box at its thinnest, cm2.
float across(Fvector half)
{
    if (half.x > half.y)
        std::swap(half.x, half.y);
    if (half.y > half.z)
        std::swap(half.y, half.z);
    return cm2 * half.x * half.y;
}

float across(const Fbox& box) { return box.is_valid() ? across(Fvector().sub(box.vMax, box.vMin).mul(0.5f)) : 0.f; }

float across(const SBoneShape& shape)
{
    switch (shape.type)
    {
    case SBoneShape::stBox: return across(shape.box.m_halfsize);
    case SBoneShape::stSphere: return cm2 * sq(shape.sphere.R);
    case SBoneShape::stCylinder: return cm2 * sq(shape.cylinder.m_radius);
    default: return 0.f;
    }
}

bool has_body(const IBoneData& bone)
{
    const SBoneShape& shape = bone.get_shape();
    return shape.type != SBoneShape::stNone && !shape.flags.is(SBoneShape::sfNoPhysics);
}

bool has_joint(const IBoneData& bone) { return has_body(bone) && bone.get_IK_data().type != jtRigid; }

template <typename Visit>
void each_of_branch(const IBoneData& bone, const Visit& visit)
{
    visit(bone);
    for (u16 i = 0; i < bone.GetNumChildren(); ++i)
        each_of_branch(bone.GetChild(i), visit);
}

const Rules& rules() { return Level().m_gore->rules(); }

bool named(const pcstr name, const xr_vector<shared_str>& words)
{
    return std::ranges::any_of(words, [name](const shared_str& word) { return strstr(name, word.c_str()); });
}

// A limb as its skeleton and its mesh have it, whoever it is on now.
Limbs::Limb limb_of(IKinematics& model, const Cut& cut)
{
    const IBoneData& bone = model.GetBoneData(cut.bone);
    float under = 0.f;
    for (u16 up = bone.GetParentID(); up != BI_NONE && under <= 0.f; up = model.GetBoneData(up).GetParentID())
        if (has_body(model.GetBoneData(up)))
            under = across(model.GetBoneData(up).get_shape());

    Limbs::Limb limb{.cut = cut, .area = 0.f};
    if (has_joint(bone))
    {
        // It breaks where it is thinner, a head at the neck; but the body of a pelvis may be as thin as a finger.
        const float own = across(bone.get_shape());
        limb.area = std::clamp(under, g_tearing->joint_least * own, own);
        return limb;
    }
    if (cut.finger)
    {
        const xr_vector<IKinematics::Strand>& strands = model.LL_Strands(cut.bone);
        if (cut.finger > strands.size())
            return limb;
        const IKinematics::Strand& strand = strands[cut.finger - 1];
        limb.root = strand.root;
        limb.form = Fbox().set(strand.least, strand.most);
    }
    else
        limb.form = branch_box(bone);
    const float own = across(*limb.form);
    limb.area = under > 0.f ? std::min(own, under) : own;
    return limb;
}

// An end has no form of its own on a body, and a hard blow drives any limb into the ground for a moment: what came off there
// would fall out of the level.
void keep_in_level(CPhysicsShell& piece, const Fvector& body, const Fvector& joint)
{
    const auto way_to = [](const Fvector& from, const Fvector& to, Fvector& way) {
        const float range = way.sub(to, from).magnitude();
        collide::rq_result met;
        return range > EPS_L && Level().ObjectSpace.RayPick(from, way.div(range), range, collide::rqtStatic, met, nullptr) ?
            std::optional(met.range) :
            std::nullopt;
    };
    const Fvector centre = piece.get_ElementByStoreOrder(0)->mass_Center();
    Fvector way;
    const Fvector from = way_to(body, joint, way) ? body : joint;
    if (const std::optional<float> clear = way_to(from, centre, way))
        piece.TransformPosition(Fmatrix().translate(
            Fvector().mad(from, way, std::max(*clear - g_tearing->clear_of_walls, 0.f)).sub(centre)));
}

Fvector scattered(const Fvector& way, const float by)
{
    Fvector aside;
    aside.random_dir();
    return Fvector().mad(way, aside, by).normalize_safe();
}
} // namespace

Rules::Rules(const CInifile& settings) : Rules(g_silent_rules->rules)
{
    for (u32 type = 0; type < ALife::eHitTypeMax; ++type)
        share[type] = 0.f;
    if (!settings.section_exist(SECTION))
        return;
    const auto number = [&](const pcstr key, float& value, const float least) {
        if (settings.line_exist(SECTION, key))
            value = std::max(settings.r_float(SECTION, key), least);
    };
    number("strength", strength, 0.01f);
    number("heaviest", heaviest, 0.f);
    number("halves", halves, 0.f);
    number("memory", memory, 0.01f);
    number("volley", volley, 0.f);
    number("blast_reach", blast_reach, 0.01f);
    number("bleeds", bleeds, 0.f);
    for (u32 type = 0; type < ALife::eHitTypeMax; ++type)
        number(ALife::g_cafHitType2String(ALife::EHitType(type)), share[type], 0.f);
    if (settings.line_exist(SECTION, "pieces"))
        pieces = settings.r_u32(SECTION, "pieces");
    read_list(settings, "ends", ends);
    read_list(settings, "fingers", fingers);
    read_list(settings, "bursts", bursts);
    read_list(settings, "spurts", spurts);
    read_list(settings, "sounds", sounds);
    if (settings.line_exist(SECTION, "stab"))
        stab = settings.r_string(SECTION, "stab");
    number("stab_bleeds", stab_bleeds, 0.f);
}

BoneSet branch(const IKinematics& model, const u16 bone)
{
    BoneSet all;
    each_of_branch(model.GetBoneData(bone), [&](const IBoneData& one) { all.set(one.GetSelfID()); });
    return all;
}

void Limbs::find(IKinematics& model, const Rules& rules, const float toughness, const bool halves)
{
    m_limbs.clear();
    const u16 bones = model.LL_BoneCount();
    const auto weighs = [&](const IBoneData& bone) {
        return model.LL_GetBoneVisible(bone.GetSelfID()) && has_body(bone) ? bone.get_mass() : 0.f;
    };
    float whole = 0.f;
    for (u16 bone = 0; bone < bones; ++bone)
        whole += weighs(model.GetBoneData(bone));

    const auto add = [&](Limb limb, const float share = 1.f, const bool half = false) {
        limb.half = half;
        if (limb.area < g_tearing->least_area)
            return;
        limb.strength = rules.strength * toughness * share * limb.area / 100.f;
        m_limbs.push_back(std::move(limb));
    };
    for (u16 bone = 0; bone < bones; ++bone)
    {
        const IBoneData& data = model.GetBoneData(bone);
        const u16 parent = data.GetParentID();
        if (parent == BI_NONE || !model.LL_GetBoneVisible(bone) || !model.LL_GetBoneVisible(parent))
            continue;
        if (has_joint(data))
        {
            float hangs = 0.f;
            each_of_branch(data, [&](const IBoneData& one) { hangs += weighs(one); });
            const bool half = halves && hangs > whole * rules.heaviest;
            if (!half || rules.halves > 0.f)
                add(limb_of(model, {bone}), half ? rules.halves : 1.f, half);
            continue;
        }
        // The first bone of a finger, not each of its joints.
        const pcstr name = model.LL_BoneName_dbg(bone);
        const auto ends_here = [&](const xr_vector<shared_str>& words) {
            return std::ranges::any_of(words, [&](const shared_str& word) {
                return strstr(name, word.c_str()) && !strstr(model.LL_BoneName_dbg(parent), word.c_str());
            });
        };
        bool jointed = false;
        each_of_branch(data, [&](const IBoneData& one) { jointed |= one.get_IK_data().type != jtRigid; });
        if (jointed || !ends_here(rules.ends))
            continue;
        const u16 strands = named(name, rules.fingers) ? u16(model.LL_Strands(bone).size()) : 0;
        for (u16 finger = strands ? 1 : 0; finger <= strands; ++finger)
            add(limb_of(model, {bone, finger}));
    }
    for (Limb& limb : m_limbs)
    {
        u16 under = model.GetBoneData(limb.cut.bone).GetParentID();
        while (under != BI_NONE && !std::ranges::contains(m_limbs, Cut{under}, &Limb::cut))
            under = model.GetBoneData(under).GetParentID();
        limb.on = under;
    }
}

void Limbs::settle(const Rules& rules, const float now, const bool alive)
{
    const float left = std::exp2((m_at - now) / rules.memory);
    const float kept = m_alive ? left : 1.f;
    m_at = now;
    m_alive = alive;
    for (Limb& limb : m_limbs)
    {
        if (limb.gives || limb.just_gave(now))
            continue;
        limb.borne *= kept;
        limb.push.mul(left);
    }
}

void Limbs::strike(const IKinematics& model, const Rules& rules, const SHit& hit, const Fvector& at, const float now,
    const bool alive, const std::function<float()>& luck)
{
    settle(rules, now, alive);
    const float force = hit.power * rules.share[hit.hit_type];
    const auto bear = [&](Limb& limb, const float share, const float tears = 1.f) {
        limb.borne += force * share * tears;
        limb.push.mad(hit.dir, force * share);
        if (limb.borne >= limb.strength)
            limb.gave_at = now;
    };
    const auto distance = [&](const Limb& limb) {
        Fvector root;
        model.LL_GetTransform(limb.cut.bone).transform_tiny(root, limb.root);
        return root.distance_to(at);
    };

    if (hit.hit_type == ALife::eHitTypeExplosion || hit.boneID == BI_NONE)
    {
        // The thinner a limb is, the less of the blast it catches.
        const Tearing& how = *g_tearing;
        for (Limb& limb : m_limbs)
        {
            const float caught = std::min(limb.area / how.blast_caught_by, 1.f);
            bear(limb, caught * (how.blast_share + how.blast_luck * luck()) / (1.f + sq(distance(limb) / rules.blast_reach)));
        }
        return;
    }

    // The joints the struck part hangs on and holds with; the nearest of them takes the blow.
    const Limb* const whole = holding(model, hit.boneID);
    const u16 part = whole ? whole->cut.bone : BI_NONE;
    Limb* nearest = nullptr;
    float range = flt_max;
    for (Limb& limb : m_limbs)
    {
        const bool struck = limb.cut.bone == part;
        if (!struck && limb.on != part)
            continue;
        const float to = distance(limb);
        // A blow to the palm is one to a finger only at its very root.
        if (!struck && limb.cut.finger && to > g_tearing->finger_root * std::sqrt(limb.area / cm2))
            continue;
        if (to < range)
        {
            range = to;
            nearest = &limb;
        }
    }
    if (!nearest)
        return;
    // A blow to what a limb hangs on, a neck, strains it as well; one to the rest of the trunk only right beside it.
    const bool beside = model.GetBoneData(nearest->cut.bone).GetParentID() == hit.boneID;
    const float reach = part != BI_NONE ? g_tearing->reach_part : beside ? g_tearing->reach_beside : g_tearing->reach_trunk;
    // The pellets of one shot leave no whole skin between them to hold.
    const bool together = nearest->struck_at == now;
    nearest->struck_at = now;
    bear(*nearest, 1.f / (1.f + sq(range / reach)), together ? rules.volley : 1.f);
}

bool Limbs::any_gives(const float now)
{
    bool any = false;
    for (Limb& limb : m_limbs)
        any |= limb.gives |= limb.just_gave(now);
    return any;
}

const Limbs::Limb* Limbs::holding(const IKinematics& model, u16 bone) const
{
    for (; bone < model.LL_BoneCount(); bone = model.GetBoneData(bone).GetParentID())
        if (const auto limb = std::ranges::find(m_limbs, bone, [](const Limb& one) { return one.cut.bone; });
            limb != m_limbs.end())
            return &*limb;
    return nullptr;
}

void Limbs::forget(const IKinematics& model, const Cut& cut)
{
    const BoneSet gone = branch(model, cut.bone);
    std::erase_if(m_limbs, [&](const Limb& limb) { return cut.finger ? limb.cut == cut : gone.test(limb.cut.bone); });
}

Body::Body(CPhysicsShellHolder& object, const bool creature) : m_object(object), m_creature(creature), m_stabs(object)
{
    const pcstr section = object.cNameSect().c_str();
    m_toughness = pSettings->read_if_exists<float>(section, "gore_strength", 1.f);
    SaveComponents::attach(SaveComponents::Torn, object.ID(), section, *this);
}

Body::~Body()
{
    Level().m_gore->remove(m_object.ID());
    SaveComponents::detach(*this);
}

IKinematics* Body::model() const { return PKinematics(m_object.Visual()); }

bool Body::comes_apart()
{
    if (!g_gore || !flesh() || m_toughness <= 0.f || !model())
        return false;
    if (m_limbs.empty())
    {
        m_limbs.find(*model(), rules(), m_toughness, m_creature);
        // Whatever else has come off is hidden, and the first bone of a piece has a cut of its own: the piece itself.
        for (const Cut& cut : m_cuts)
            if (cut.finger)
                m_limbs.forget(*model(), cut);
    }
    return !m_limbs.empty();
}

void Body::strike(const SHit& hit)
{
    if (hit.power * rules().share[hit.hit_type] <= 0.f || !comes_apart())
        return;
    const IKinematics& body = *model();
    Fvector at{};
    if (hit.boneID < body.LL_BoneCount())
        body.LL_GetTransform(hit.boneID).transform_tiny(at, hit.p_in_bone_space);
    else
        at = body.LL_GetTransform(model()->LL_GetBoneRoot()).c;
    const CEntityAlive* const creature = m_creature ? m_object.cast_entity_alive() : nullptr;
    m_limbs.strike(body, rules(), hit, at, Device.fTimeGlobal, creature && creature->g_Alive(),
        [] { return ::Random.randF(); });
}

float Body::kick(CPhysicsShell& shell, const SHit& hit)
{
    if (hit.hit_type == ALife::eHitTypeExplosion || !comes_apart())
        return hit.phys_impulse();
    const Limbs::Limb* const limb = m_limbs.holding(*model(), hit.boneID);
    CPhysicsElement* const struck = limb && !limb->half ? shell.get_Element(hit.boneID) : nullptr;
    if (!struck)
        return hit.phys_impulse();
    if (std::exchange(m_kicked_at, Device.fTimeGlobal) != Device.fTimeGlobal)
        m_kicked = 0.f;
    const float mass = struck->getMass();
    const float taken = std::min(hit.phys_impulse(), mass * std::max(g_tearing->thrown - m_kicked, 0.f));
    m_kicked += taken / mass;
    return taken;
}

bool Body::gives() { return g_gore && !m_limbs.empty() && m_limbs.any_gives(Device.fTimeGlobal); }

bool Body::tear(CPhysicsShell& shell, const std::function<bool(u16)>& waits)
{
    xr_vector<Limbs::Limb> going;
    for (const Limbs::Limb& limb : m_limbs.all())
        if (limb.gives && !(waits && waits(limb.cut.bone)))
            going.push_back(limb);
    // A finger goes before the hand it is on.
    const auto depth = [&](const Limbs::Limb& limb) {
        u32 steps = 0;
        for (u16 up = limb.cut.bone; up != BI_NONE; up = model()->GetBoneData(up).GetParentID())
            ++steps;
        return steps;
    };
    std::ranges::stable_sort(going, std::greater(), depth);
    bool any = false;
    for (const Limbs::Limb& limb : going)
    {
        const u16 bone = limb.cut.bone;
        if (limb.form ? shell.CutOff(bone, *limb.form, limb.cut.number()) : shell.BreakJoint(bone))
        {
            any = true;
            m_partings.push_back({limb.cut, limb.push});
        }
        m_limbs.forget(*model(), limb.cut);
    }
    return any;
}

void Body::part(const Cut& cut, Body& piece)
{
    const BoneSet off = branch(*model(), cut.bone);
    const auto goes = [&](const Cut& other) { return !cut.finger && off.test(other.bone); };
    piece.m_cuts = {cut};
    piece.m_toughness = m_toughness;
    std::ranges::copy_if(m_cuts, std::back_inserter(piece.m_cuts), goes);
    std::erase_if(m_cuts, goes);
    m_cuts.push_back(cut);
    m_limbs.forget(*model(), cut);
    show();
    piece.show();

    Fvector push{};
    if (const auto parting = std::ranges::find(m_partings, cut, &Parting::cut); parting != m_partings.end())
    {
        push = parting->push;
        m_partings.erase(parting);
    }
    const Stump kept = stump_of(cut);
    CPhysicsShell& shell = *piece.m_object.PPhysicsShell();
    CPhysicsShell& body = *m_object.PPhysicsShell();
    keep_in_level(shell, body.get_ElementByStoreOrder(0)->mass_Center(), kept.at);
    Fvector velocity, spin;
    // It leaves with the body and with what the blow gives a thing of its own weight: the blows of the game are made for a
    // whole body and throw it farther than bullets do.
    body.get_LinearVel(velocity);
    const Tearing& how = *g_tearing;
    if (const float speed = velocity.magnitude(); speed > how.thrown)
        velocity.mul(how.thrown / speed);
    velocity.mad(kept.out, roll_of(how.leaves_at));
    const float force = push.magnitude();
    const float thrown = std::min(force * how.momentum / shell.getMass(), how.thrown);
    if (force > EPS)
        velocity.mad(push, thrown / force);
    shell.set_LinearVel(velocity);
    spin.random_dir().mul(roll_of(how.spin) * (how.spin_speed + thrown) / how.spin_arm);
    shell.set_AngularVel(spin);

    open_wound();
    piece.open_wound();
    burst(kept, true);
    const Stump torn = piece.stump_of(cut);
    piece.burst(torn, false);
    piece.stain(torn);
}

void Body::show()
{
    IKinematics* const body = model();
    if (!body || m_cuts.empty())
        return;
    const u16 root = body->LL_GetBoneRoot();
    BoneSet gone;
    xr_vector<std::pair<u16, u16>> strands;
    for (const Cut& cut : m_cuts)
    {
        const BoneSet off = branch(*body, cut.bone);
        const bool itself = cut.bone == root;
        if (itself)
            gone |= BoneSet::all() - off;
        else if (!cut.finger)
            gone |= off;
        for (u16 finger = 1, fingers = cut.finger ? u16(body->LL_Strands(cut.bone).size()) : 0; finger <= fingers; ++finger)
            if (itself != (finger == cut.finger))
                strands.emplace_back(cut.bone, finger - 1);
    }
    body->LL_Tear(gone, strands);
    if (m_creature)
        return;
    // The fingers of a hand and the like, which no body of the physics moves, stand as those of the dead do.
    if (IKinematicsAnimated* const animated = body->dcast_PKinematicsAnimated())
        if (const MotionID motion = animated->ID_Cycle_Safe(g_struck_body->lies_motion))
            animated->PlayCycle(motion);
    Level().m_gore->add(m_object.ID());
}

Body::Stump Body::stump_of(const Cut& cut) const
{
    IKinematics& body = *model();
    const IBoneData& bone = body.GetBoneData(cut.bone);
    const Limbs::Limb limb = limb_of(body, cut);
    const bool own = cut.bone == body.LL_GetBoneRoot();
    // The hidden bone of what has gone is not anywhere.
    const Fmatrix place = cut.finger || own ?
        body.LL_GetTransform(cut.bone) :
        Fmatrix().mul_43(body.LL_GetTransform(bone.GetParentID()), bone.get_bind_transform());
    Stump stump;
    place.transform_tiny(stump.at, limb.root);
    Fvector inside = bone.get_center_of_mass();
    if (limb.form)
        limb.form->getcenter(inside);
    place.transform_tiny(inside);
    if (own)
        stump.out.sub(stump.at, inside);
    else if (limb.form)
        stump.out.sub(inside, stump.at);
    else
        stump.out.sub(stump.at, body.LL_GetTransform(bone.GetParentID()).c);
    stump.out.normalize_safe();
    if (stump.out.square_magnitude() < EPS)
        stump.out.set(0.f, 1.f, 0.f);
    m_object.XFORM().transform_tiny(stump.at);
    m_object.XFORM().transform_dir(stump.out);
    stump.size = std::clamp(std::sqrt(limb.area / g_blood->arm), g_blood->size_least, g_blood->size_most);
    return stump;
}

void Body::spurt(const Stump& stump, const xr_vector<shared_str>& effects)
{
    if (effects.empty())
        return;
    Fmatrix place;
    place.k = stump.out;
    Fvector::generate_orthonormal_basis(place.k, place.j, place.i);
    place.c = stump.at;
    CParticlesObject* const effect = CParticlesObject::Create(::Random.pick(effects).c_str(), TRUE);
    effect->UpdateParent(place, Fvector{});
    g_pGamePersistent->ps_schedule_play(effect);
}

void Body::burst(const Stump& stump, const bool loud)
{
    const Blood& how = *g_blood;
    const bool small = stump.size < how.finger;
    spurt(stump, loud && !small ? rules().bursts : rules().spurts);
    if (!loud)
        return;

    Fvector at = stump.at;
    if (!small && !rules().sounds.empty())
        Level().m_gore->sound().play_no_feedback(nullptr, 0, 0.f, &at);

    const auto random = [&](const Fvector2& between) { return stump.size * roll_of(between); };
    constexpr Fvector down{0.f, -1.f, 0.f};
    if (Level().m_gore->pools(stump.at))
        CEntityAlive::MarkBlood(&m_object, down, stump.at, random(how.pool_size));
    for (u32 i = 0, count = small ? how.marks_small : how.marks; i < count; ++i)
        CEntityAlive::MarkBlood(&m_object, scattered(stump.out, how.marks_aside), stump.at, random(how.mark_size));
    // Drops farther off, wherever they fly.
    for (u32 i = 0, count = small ? how.drops_small : how.drops; i < count; ++i)
        CEntityAlive::MarkBlood(&m_object, scattered(down, how.drops_aside), stump.at, random(how.drop_size), true);
    stain(stump);
}

// The clothes or the skin around the wound, soaked at the edge and splashed farther off.
void Body::stain(const Stump& stump)
{
    const Blood& how = *g_blood;
    const u32 count = stump.size < how.finger ? how.stains_small : how.stains;
    for (u32 i = 0; i < count; ++i)
    {
        const float off = float(i) / float(count);
        Fvector aside, from;
        aside.random_dir();
        aside.mad(stump.out, -aside.dotproduct(stump.out)).normalize_safe();
        from.mad(stump.at, stump.out, -(how.stain_from + how.stain_off * off) * stump.size)
            .mad(aside, how.stain_aside * std::max(stump.size, 1.f));
        CEntityAlive::StainWithBlood(
            m_object, Fvector(aside).invert(), from, stump.size * (how.stain_size - how.stain_less * off) * roll_of(how.stain_spread));
    }
}

// It is kept from falling asleep for as long as it bleeds.
void Body::open_wound()
{
    if (!m_bleeds_until)
        m_object.processing_activate();
    m_bleeds_until = Device.fTimeGlobal + rules().bleeds;
}

void Body::bleed()
{
    if (!m_bleeds_until)
        return;
    const float now = Device.fTimeGlobal;
    if (now >= *m_bleeds_until || m_cuts.empty())
    {
        m_bleeds_until.reset();
        m_object.processing_deactivate();
        return;
    }
    if (now < m_drips_at)
        return;
    const float left = (*m_bleeds_until - now) / std::max(rules().bleeds, EPS);
    const Blood& how = *g_blood;
    m_drips_at = now + roll_of(how.drips_every) / std::max(left, how.drips_least);
    const Stump stump = stump_of(::Random.pick(m_cuts));
    // Where it has come to rest, a pool gathers under it.
    Fvector velocity{};
    if (const CPhysicsShell* const shell = m_object.PPhysicsShell())
        shell->get_LinearVel(velocity);
    if (stump.size > how.pools_from && velocity.square_magnitude() < _sqr(how.at_rest) && Level().m_gore->pools(stump.at))
        CEntityAlive::MarkBlood(&m_object, {0.f, -1.f, 0.f}, stump.at, stump.size * roll_of(how.pool_under));
    // Marks darken each other: a few of them make a pool, many a black hole.
    if (::Random.randF() < how.mark_chance)
        CEntityAlive::MarkBlood(&m_object, scattered({0.f, -1.f, 0.f}, how.mark_aside), stump.at,
            std::max(stump.size, how.mark_least) * (roll_of(how.mark_under) + how.mark_fresh * left));
    if (::Random.randF() < left * std::min(stump.size, 1.f))
        burst(stump, false);
}

void Body::forget()
{
    m_stabs.forget();
    m_cuts.clear();
    m_partings.clear();
    m_limbs = {};
}

void Body::save_state(SaveComponents::Writer& record) const
{
    if (m_cuts.empty())
        return;
    record.write(m_toughness);
    record.write(u16(m_cuts.size()));
    for (const Cut& cut : m_cuts)
        record.write(cut.number());
}

void Body::load_state(SaveComponents::Reader& record, u16 /*version*/)
{
    const IKinematics* const body = model();
    const float toughness = record.read<float>();
    xr_vector<Cut> cuts;
    for (u16 left = record.read<u16>(); left && record.good(); --left)
        cuts.push_back(Cut::of(record.read<u16>()));
    if (!m_creature && record.good() && std::isfinite(toughness))
        m_toughness = toughness;
    // Another model than the one that was cut stays whole.
    if (record.good() && body && std::ranges::all_of(cuts, [&](const Cut& cut) { return cut.bone < body->LL_BoneCount(); }))
        m_cuts = std::move(cuts);
}

Scene::Scene() : m_rules(*pSettings)
{
    for (const shared_str& name : m_rules.sounds)
        m_sounds.emplace_back().create(name.c_str(), st_Effect, sg_SourceType);
    if (!g_pGamePersistent || !g_pGamePersistent->HasEffects())
        return;
    if (!m_rules.stab.empty())
        g_pGamePersistent->Effects().bank().prepare(m_rules.stab.c_str());
    // Where the drops of the effects of blood come down there is a mark.
    g_pGamePersistent->Effects().player().listen(effects::Ear::Game, [](const effects::Heard& heard) {
        if (heard.channel != "blood_lands")
            return;
        const auto numbers = [&](const pcstr name, const int count) {
            const auto* const field = heard.record->find(name);
            return field && field->type.width == count ? &heard.numbers[field->slot] : nullptr;
        };
        const float *const at = numbers("position", 3), *const up = numbers("normal", 3), *const wide = numbers("size", 1);
        // An effect of a mod may have a channel of its own by this name.
        if (!at || !up || !wide)
            return;
        const float size = *wide;
        const Fvector normal{up[0], up[1], up[2]};
        CEntityAlive::MarkBlood(nullptr, Fvector(normal).invert(), Fvector{at[0], at[1], at[2]}.mad(normal, g_blood->lands_above), size,
            size < g_blood->drop_under);
    });
}

Scene::~Scene()
{
    if (g_pGamePersistent && g_pGamePersistent->HasEffects())
        g_pGamePersistent->Effects().player().listen(effects::Ear::Game, {});
}

bool Scene::pools(const Fvector& at)
{
    const float apart = g_blood->pools_apart;
    if (std::ranges::any_of(m_pools | std::views::take(std::min(m_pooled, m_pools.size())), [&](const Fvector& other) { return other.distance_to_sqr(at) < _sqr(apart); }))
        return false;
    m_pools[m_pooled++ % m_pools.size()] = at;
    return true;
}

ref_sound& Scene::sound() { return ::Random.pick(m_sounds); }

void Scene::add(const u16 piece)
{
    if (std::ranges::contains(m_pieces, piece))
        return;
    m_pieces.push_back(piece);
    if (m_pieces.size() <= m_rules.pieces)
        return;
    // The one farthest from the eyes goes, never the one that has just come.
    const auto far_off = [](const u16 id) {
        const IGameObject* const object = Level().Objects.net_Find(id);
        return object ? Device.vCameraPosition.distance_to_sqr(object->Position()) : flt_max;
    };
    const auto last = std::ranges::max_element(m_pieces.begin(), m_pieces.end() - 1, {}, far_off);
    if (last == m_pieces.end() - 1)
        return;
    if (CGameObject* const object = smart_cast<CGameObject*>(Level().Objects.net_Find(*last)))
        object->DestroyObject();
    m_pieces.erase(last);
}
} // namespace gore
