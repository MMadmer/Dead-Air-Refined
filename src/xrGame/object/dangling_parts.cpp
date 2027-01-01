// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "object/dangling_parts.h"

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/RenderVisual.h"
#include "object/entity_alive.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Tuning.h"
#include "xrCore/xr_ini.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace dangling
{
namespace
{
constexpr pcstr told_in = "dangling";

// configs\engine\dangling_parts.ltx
struct Hanging
{
    float least_lever, least_hanging, hangs_down_from;
    float as_mirrored, off_the_middle, aside_from;
    float limb_reaches;
    u32 limb_bones, hose_bones;
    float swings_of_metre, slowest, fastest;
    float stiffer_single, stiffer_ear;
    float damping_single, damping_chain;
    float most_single, most_chain;

    void Read(const Tuning::Section& in)
    {
        in(least_lever, "least_lever");
        in(least_hanging, "least_hanging", EPS_L);
        in(hangs_down_from, "hangs_down_from");
        in(as_mirrored, "as_mirrored");
        in(off_the_middle, "off_the_middle");
        in(aside_from, "aside_from", EPS_L);
        in(limb_reaches, "limb_reaches");
        in(limb_bones, "limb_bones");
        in(hose_bones, "hose_bones");
        in(swings_of_metre, "swings_of_metre");
        in(slowest, "slowest");
        in(fastest, "fastest", slowest);
        in(stiffer_single, "stiffer_single");
        in(stiffer_ear, "stiffer_ear");
        in(damping_single, "damping_single");
        in(damping_chain, "damping_chain");
        in(most_single, "most_single");
        in(most_chain, "most_chain");
    }
};
const Tuning::Table<Hanging> g_hanging{"engine_dangling_parts"};

using Words = xr_vector<xr_string>;
struct BoneWords
{
    Words limb_words, limb_endings, trunk_words, trunk_endings, head_endings, face_words, face_endings;
    Words weapon_words, weapon_endings, loose_words, ear_runs;

    void Read(const Tuning::Section& in)
    {
        in(limb_words, "limb_words");
        in(limb_endings, "limb_endings");
        in(trunk_words, "trunk_words");
        in(trunk_endings, "trunk_endings");
        in(head_endings, "head_endings");
        in(face_words, "face_words");
        in(face_endings, "face_endings");
        in(weapon_words, "weapon_words");
        in(weapon_endings, "weapon_endings");
        in(loose_words, "loose_words");
        in(ear_runs, "ear_runs");
    }
};
const Tuning::Table<BoneWords> g_bone_words{"engine_dangling_words"};

bool letter(const char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }

bool has_word(const pcstr name, const Words& words)
{
    return std::ranges::any_of(words, [&](const xr_string& word) { return strstr(name, word.c_str()) != nullptr; });
}

bool ends_run(const pcstr name, const pcstr word, const bool whole = false)
{
    const size_t length = xr_strlen(word);
    for (pcstr at = strstr(name, word); at; at = strstr(at + 1, word))
        if (!letter(at[length]) && (!whole || at == name || !letter(at[-1])))
            return true;
    return false;
}

bool has_ending(const pcstr name, const Words& words, const bool whole = false)
{
    return std::ranges::any_of(words, [&](const xr_string& word) { return ends_run(name, word.c_str(), whole); });
}

// Three of them with commas between.
bool read_numbers(pcstr text, float (&numbers)[3])
{
    for (float& number : numbers)
    {
        if (&number != numbers && *text++ != ',')
            return false;
        char* end{};
        number = strtof(text, &end);
        if (end == text || !std::isfinite(number))
            return false;
        text = end + strspn(end, " \t");
    }
    return !*text;
}

enum class Role : u8
{
    Unknown,
    Trunk, // the body itself: what carries a limb or the head
    Head,
    Limb,
    Fixed, // the face and the weapon
};

struct Joint
{
    pcstr name{};
    u16 parent{BI_NONE};
    Role role{Role::Unknown};
    bool shaped{}; // the physics has a body for it
    bool swings{};
    u32 bones{1}; // of the longest chain from here on, this one included
    float reach{}; // metres of that chain
    Fmatrix bound{Fidentity}; // about its parent as the skeleton is bound
    Fmatrix place{Fidentity}; // in the model
    Fvector arm{}; // from the joint to the middle of its skin, in the model
    Fvector end{}; // of the chain, in the model
};

class Skeleton
{
public:
    explicit Skeleton(std::span<CBoneData* const> bones);

    void look();
    void listen(const CInifile& told, pcstr model);
    xr_vector<Part> parts() const;

private:
    struct Wish
    {
        u16 bone{};
        bool swings{}, numbers{};
        float frequency{}, damping{}, most{};
    };

    bool hangs_on(u16 bone, u16 over) const;
    bool twin(u16 bone) const;
    bool hangs_down(u16 bone) const;
    bool ear(u16 bone) const;
    bool swings(u16 bone) const;
    const Wish* wished(u16 bone) const;

    xr_vector<Joint> m_joints;
    xr_vector<u16> m_order; // the parents before their children
    xr_vector<Wish> m_wishes;
    float m_size{};
};

Skeleton::Skeleton(const std::span<CBoneData* const> bones) : m_joints(bones.size())
{
    const u32 count = u32(bones.size());
    m_order.reserve(count);
    for (u16 i = 0; i < count; ++i)
    {
        const u16 parent = bones[i]->GetParentID();
        m_joints[i].parent = parent < count ? parent : BI_NONE;
        if (m_joints[i].parent == BI_NONE)
            m_order.push_back(i);
    }
    for (size_t next = 0; next < m_order.size(); ++next)
        for (u16 i = 0; i < count; ++i)
            if (m_joints[i].parent == m_order[next])
                m_order.push_back(i);

    Fbox box;
    box.invalidate();
    for (const u16 i : m_order)
    {
        const CBoneData& bone = *bones[i];
        Joint& joint = m_joints[i];
        joint.name = bone.name.c_str() ? bone.name.c_str() : "";
        joint.shaped = bone.shape.type != SBoneShape::stNone;
        joint.bound = joint.place = bone.bind_transform;
        if (joint.parent != BI_NONE)
            joint.place.mulA_43(m_joints[joint.parent].place);
        joint.end = joint.place.c;
        box.modify(joint.place.c);

        // The box of the skin tells where it is; a bone without a skin is given a box of no size at the joint.
        const Fvector& half = bone.obb.m_halfsize;
        if (std::max({half.x, half.y, half.z}) > 1e-4f || bone.obb.m_translate.magnitude() > 1e-3f)
            joint.place.transform_dir(joint.arm, bone.obb.m_translate);
    }
    m_size = m_order.empty() ? 0.f : box.vMax.distance_to(box.vMin);

    for (const u16 i : m_order)
    {
        Joint& joint = m_joints[i];
        if (std::ranges::any_of(m_joints, [&](const Joint& other) { return other.parent == i; }))
            continue;
        joint.end.mad(joint.place.c, joint.arm, 2.f);
        joint.reach = joint.end.distance_to(joint.place.c);
    }
    for (auto i = m_order.rbegin(); i != m_order.rend(); ++i)
    {
        const Joint& joint = m_joints[*i];
        if (joint.parent == BI_NONE)
            continue;
        Joint& over = m_joints[joint.parent];
        const float reach = joint.reach + joint.place.c.distance_to(over.place.c);
        if (over.bones > joint.bones + 1 || (over.bones == joint.bones + 1 && over.reach >= reach))
            continue;
        over.bones = joint.bones + 1;
        over.reach = reach;
        over.end = joint.end;
    }
}

bool Skeleton::hangs_on(u16 bone, const u16 over) const
{
    while (bone != BI_NONE && bone != over)
        bone = m_joints[bone].parent;
    return bone == over;
}

bool Skeleton::twin(const u16 bone) const
{
    const Joint& joint = m_joints[bone];
    if (std::abs(joint.place.c.x) < g_hanging->off_the_middle)
        return false;
    Fvector other = joint.place.c;
    other.x = -other.x;
    return std::ranges::any_of(m_joints, [&](const Joint& it) {
        return &it != &joint && it.bones == joint.bones && it.place.c.distance_to(other) < g_hanging->as_mirrored;
    });
}

bool Skeleton::hangs_down(const u16 bone) const
{
    const Joint& joint = m_joints[bone];
    const Fvector goes = Fvector().sub(joint.end, joint.place.c);
    return -goes.y >= goes.magnitude() * g_hanging->hangs_down_from && goes.magnitude() > g_hanging->least_hanging;
}

bool Skeleton::ear(const u16 bone) const
{
    const Joint& joint = m_joints[bone];
    return joint.parent != BI_NONE && m_joints[joint.parent].role == Role::Head && joint.bones < g_hanging->hose_bones;
}

// Asked of a bone nothing is known of, once the roles of all are.
bool Skeleton::swings(const u16 bone) const
{
    const Joint& joint = m_joints[bone];
    const float lever = joint.end.distance_to(joint.place.c) / float(joint.bones > 1 ? 1 : 2);
    const float least_lever = g_hanging->least_lever, least_hanging = g_hanging->least_hanging;
    if (has_word(joint.name, g_bone_words->loose_words))
        return lever > least_hanging;
    switch (m_joints[joint.parent].role)
    {
    case Role::Trunk: // a tail, a cloak, a mane; or a pouch, which hangs
        return lever > least_hanging && (joint.bones > 1 || hangs_down(bone));
    case Role::Head: // a hose; or one of two ears: what is alone there is a jaw
        return lever > least_lever && (joint.bones >= g_hanging->hose_bones || twin(bone) ||
            has_ending(joint.name, g_bone_words->ear_runs, true));
    case Role::Limb: // a holster: what is on both sides is a muscle or a claw
        return lever > least_lever && !twin(bone) && hangs_down(bone);
    default: return false;
    }
}

void Skeleton::look()
{
    const BoneWords& words = *g_bone_words;
    bool limbs = false;
    for (const u16 i : m_order)
    {
        Joint& joint = m_joints[i];
        const pcstr name = joint.name;
        const Role over = joint.parent == BI_NONE ? Role::Trunk : m_joints[joint.parent].role;
        if (has_word(name, words.weapon_words) || has_ending(name, words.weapon_endings) || over == Role::Fixed)
            joint.role = Role::Fixed;
        else if (has_word(name, words.limb_words) || has_ending(name, words.limb_endings))
            joint.role = Role::Limb;
        else if (has_word(name, words.face_words) || has_ending(name, words.face_endings))
            joint.role = Role::Fixed;
        else if (has_ending(name, words.head_endings))
            joint.role = Role::Head;
        else if (joint.parent == BI_NONE || has_word(name, words.trunk_words) ||
            has_ending(name, words.trunk_endings))
            joint.role = Role::Trunk;
        else if (over != Role::Limb && joint.shaped && joint.bones >= g_hanging->limb_bones && twin(i) &&
            joint.reach > m_size * g_hanging->limb_reaches && !has_word(name, words.loose_words))
            joint.role = Role::Limb;
        limbs |= joint.role == Role::Limb;
    }
    // Of a skeleton nothing is known of, nothing is supposed.
    if (!limbs)
        return;

    for (const u16 i : m_order)
    {
        if (m_joints[i].role != Role::Limb && m_joints[i].role != Role::Head)
            continue;
        for (u16 over = m_joints[i].parent; over != BI_NONE && m_joints[over].role == Role::Unknown;
             over = m_joints[over].parent)
            m_joints[over].role = Role::Trunk;
    }
    for (const u16 i : m_order)
    {
        Joint& joint = m_joints[i];
        if (joint.role == Role::Unknown && joint.parent != BI_NONE)
            joint.swings = m_joints[joint.parent].swings || swings(i);
    }
}

void Skeleton::listen(const CInifile& told, const pcstr model)
{
    if (!told.section_exist(told_in))
        return;
    if (told.line_exist(told_in, "find") && !told.r_bool(told_in, "find"))
        for (Joint& joint : m_joints)
            joint.swings = false;

    for (const CInifile::Item& line : told.r_section(told_in).Data)
    {
        const pcstr name = line.first.c_str();
        if (!name || !name[0] || !xr_stricmp(name, "find"))
            continue;
        const auto named =
            std::ranges::find_if(m_joints, [&](const Joint& joint) { return !xr_stricmp(joint.name, name); });
        if (named == m_joints.end())
        {
            Msg("! model '%s': its section [%s] names the bone '%s', which it has not", model, told_in, name);
            continue;
        }

        const pcstr value = line.second.c_str() ? line.second.c_str() : "";
        Wish wish{.bone = u16(named - m_joints.begin()), .swings = true};
        if (float numbers[3]; read_numbers(value, numbers))
        {
            wish.numbers = true;
            wish.swings = numbers[0] > 0.f && numbers[2] > 0.f;
            wish.frequency = numbers[0];
            wish.damping = clampr(numbers[1], 0.05f, 1.f);
            wish.most = clampr(numbers[2], 0.f, 90.f) * PI / 180.f;
        }
        else if (value[0])
        {
            wish.swings = CInifile::isBool(value);
            if (!wish.swings && xr_stricmp(value, "false") && xr_stricmp(value, "off") && xr_stricmp(value, "no") &&
                xr_strcmp(value, "0"))
            {
                Msg("! model '%s': [%s] %s = %s is neither false nor three numbers: swings a second, damping, degrees",
                    model, told_in, name, value);
                continue;
            }
        }

        if (!wish.swings)
            for (u16 i = 0; i < m_joints.size(); ++i)
                if (hangs_on(i, wish.bone))
                    m_joints[i].swings = false;
        m_wishes.push_back(wish);
    }
    for (const Wish& wish : m_wishes)
        if (wish.swings)
            m_joints[wish.bone].swings = true;
}

const Skeleton::Wish* Skeleton::wished(const u16 bone) const
{
    const auto of_bone = std::ranges::find(m_wishes, bone, &Wish::bone);
    return of_bone == m_wishes.end() ? nullptr : &*of_bone;
}

xr_vector<Part> Skeleton::parts() const
{
    const Hanging& how = *g_hanging;
    xr_vector<Part> found;
    for (const u16 i : m_order)
    {
        const Joint& joint = m_joints[i];
        if (!joint.swings || joint.parent == BI_NONE)
            continue;

        const auto over = std::ranges::find(found, joint.parent, &Part::bone);
        Link link;
        link.over = over == found.end() ? on_the_body : u16(over - found.begin());

        // The bone of the body the chain hangs on, and how many links there are from it on.
        u16 first = i, links = u16(joint.bones);
        for (; m_joints[first].parent != BI_NONE && m_joints[m_joints[first].parent].swings; first = m_joints[first].parent)
            ++links;
        const Joint& body = m_joints[m_joints[first].parent == BI_NONE ? first : m_joints[first].parent];

        const auto in_bone = [&](const Fvector& v) {
            return Fvector().set(v.dotproduct(joint.place.i), v.dotproduct(joint.place.j), v.dotproduct(joint.place.k));
        };
        // The last bone of a chain that has no skin of its own goes on as the one before it.
        Fvector arm = Fvector().sub(joint.end, joint.place.c);
        if (link.over != on_the_body && arm.magnitude() < how.least_hanging)
            arm.sub(joint.place.c, m_joints[joint.parent].place.c);
        const float length = std::max(arm.magnitude(), how.least_hanging);
        arm.mul(0.5f);
        link.arm = in_bone(arm);
        link.down = in_bone(Fvector().set(0.f, -1.f, 0.f));
        link.bound = joint.bound;

        const bool of_ears = links < how.hose_bones && ear(first);
        if (of_ears || hangs_down(first))
        {
            // Away from the middle of the bone of the body, across the arm.
            Fvector middle = joint.place.c, away;
            middle.add(arm);
            away.sub(middle, Fvector().add(body.place.c, body.arm));
            away.mad(arm, -away.dotproduct(arm) / std::max(arm.square_magnitude(), EPS_S));
            if (away.magnitude() > how.aside_from)
                link.away = in_bone(away.normalize());
        }

        const bool chain = links > 1;
        const float stiffer = of_ears ? how.stiffer_ear : chain ? 1.f : how.stiffer_single;
        link.frequency = clampr(how.swings_of_metre * stiffer / std::sqrt(length), how.slowest, how.fastest);
        link.damping = chain ? how.damping_chain : how.damping_single;
        link.most = (chain ? how.most_chain : how.most_single) * PI / 180.f;
        link.share = 1.f / std::sqrt(float(links));
        if (const Wish* const told = wished(i); told && told->numbers)
        {
            link.frequency = told->frequency;
            link.damping = told->damping;
            link.most = told->most;
        }
        found.push_back({.bone = i, .parent = joint.parent, .link = link});
    }
    return found;
}
} // namespace

xr_vector<Part> find_parts(const std::span<CBoneData* const> bones, const CInifile* const told, const pcstr model)
{
    Skeleton skeleton(bones);
    skeleton.look();
    if (told)
        skeleton.listen(*told, model);
    return skeleton.parts();
}
} // namespace dangling

namespace
{
// Over the turns of the aim and the springs of the hits.
constexpr u8 comes_last = 200;
} // namespace

void DanglingParts::take(IRenderVisual* const visual, const shared_str& name)
{
    // The model before this one is gone, and its layers with it.
    m_taken = visual;
    m_name = name;
    m_parts.clear();
    m_shown.clear();

    IKinematics* const model = visual ? visual->dcast_PKinematics() : nullptr;
    if (!model)
        return;
    xr_vector<CBoneData*> bones(model->LL_BoneCount());
    for (u16 i = 0; i < bones.size(); ++i)
        bones[i] = &model->LL_GetData(i);
    const xr_vector<dangling::Part> found = dangling::find_parts(bones, model->LL_UserData(), name.c_str());

    xr_vector<dangling::Link> links;
    for (const dangling::Part& part : found)
    {
        links.push_back(part.link);
        m_parts.push_back({.bone = part.bone, .parent = part.parent, .bound = part.link.bound});
    }
    m_shown.resize(m_parts.size());
    m_swings.set(links);
    if (!m_parts.empty())
        declare(*model);
}

void DanglingParts::declare(IKinematics& model)
{
    m_shown_bones = model.LL_GetBonesVisibleStamp();
    for (Hung& part : m_parts)
    {
        model.RemoveLayer(part.layer);
        part.layer = model.AddLayer({.bone = part.bone, .kind = poses::LayerKind::BoneTurn, .order = comes_last});
        part.given = Fidentity;
    }
    m_swings.forget();
    m_swinging = false;
}

void DanglingParts::rest(IKinematics& model)
{
    if (!m_swinging)
        return;
    for (Hung& part : m_parts)
    {
        part.given = Fidentity;
        model.SetLayer(part.layer, part.given);
    }
    m_swings.forget();
    m_swinging = false;
}

void DanglingParts::update(CEntityAlive& body)
{
    if (body.PPhysicsShell())
    {
        // The physics has the bones, and it let go of all the layers.
        m_taken = nullptr;
        m_parts.clear();
        return;
    }
    // Turns that were just declared are not in the last pose: the next one is waited for.
    if (m_taken != body.Visual() || m_name != body.cNameVisual())
    {
        if (body.g_Alive())
            take(body.Visual(), body.cNameVisual());
        else
            m_parts.clear();
        return;
    }
    if (m_parts.empty())
        return;

    IKinematics& model = *body.Visual()->dcast_PKinematics();
    // A model that was given out anew has another number too, and none of the layers.
    if (model.LL_GetBonesVisibleStamp() != m_shown_bones)
    {
        declare(model);
        return;
    }

    const bool goes_on = m_frame + 1 == Device.dwFrame;
    m_frame = Device.dwFrame;
    if (!body.InPicture())
    {
        rest(model);
        return;
    }
    if (!goes_on)
        m_swings.forget();

    // The pose is that of the last frame, the place of the body that of this one.
    const BoneSet& visible = model.LL_GetBonesVisible();
    for (size_t i = 0; i < m_parts.size(); ++i)
    {
        const Hung& part = m_parts[i];
        dangling::Shown& shown = m_shown[i];
        if (!visible.test(part.bone) || !visible.test(part.parent))
        {
            shown = {.on = body.XFORM(), .about = part.bound};
            continue;
        }
        const Fmatrix& over = model.LL_GetTransform(part.parent);
        shown.on.mul_43(body.XFORM(), over);
        shown.about.mul_43(Fmatrix().invert(over), model.LL_GetTransform(part.bone));
        shown.about.mulB_43(Fmatrix().invert(part.given));
    }
    m_swings.move(m_shown, body.XFORM().j, Device.fTimeDelta);

    for (size_t i = 0; i < m_parts.size(); ++i)
    {
        m_parts[i].given = m_swings.turn(i);
        model.SetLayer(m_parts[i].layer, m_parts[i].given);
    }
    m_swinging = true;
}
