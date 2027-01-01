// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "item/da_hud_hands.h"

#include "xrCore/Animation/Motion.hpp"
#include "xrCore/Tuning.h"

#include <optional>
#include <string_view>

namespace
{
bool same_place(const Fmatrix& a, const Fmatrix& b) { return !memcmp(&a, &b, sizeof(Fmatrix)); }

using TwoNames = std::array<shared_str, 2>; // the rigs differ
using ArmNames = std::array<shared_str, 3>; // the shoulder, the elbow, the wrist

struct HandsBones
{
    TwoNames right_clavicle, left_clavicle;
    ArmNames right_arm, left_arm;
    shared_str arm_beginning;

    void Read(const Tuning::Section& in)
    {
        in(right_clavicle, "right_clavicle");
        in(left_clavicle, "left_clavicle");
        in(right_arm, "right_arm");
        in(left_arm, "left_arm");
        in(arm_beginning, "arm_beginning");
    }
};
const Tuning::Table<HandsBones> g_hands_bones{"engine_hands_bones"};

u16 shoulder(IKinematics& model, const TwoNames& names)
{
    const u16 bone = model.LL_BoneID(names[0].c_str());
    return bone != BI_NONE ? bone : model.LL_BoneID(names[1].c_str());
}

BoneSet arm_below(const IKinematics& model, u16 top)
{
    BoneSet arm;
    for (u16 bone = 0; bone < model.LL_BoneCount(); ++bone)
    {
        u16 above = bone;
        while (above != BI_NONE && above != top)
            above = model.GetBoneData(above).GetParentID();
        arm.set(bone, above == top);
    }
    return arm;
}

BoneSet bones_of(const CPartDef& part)
{
    BoneSet bones;
    for (const u32 bone : part.bones)
        bones.set(bone);
    return bones;
}

u16 part_with(const CPartition& parts, u16 bone)
{
    for (u16 part = 0; part < parts.count(); ++part)
        if (bones_of(parts.part(part)).test(bone))
            return part;
    return BI_NONE;
}

// Another part goes along with a motion that plays, from the moment it is at.
void play_along(IKinematicsAnimated& model, u16 part, const BlendRef& motion)
{
    const BlendRef along = model.PlayCycle(part, motion->motionID, TRUE);
    if (!along || !motion)
        return;
    const u16 of = along->bone_or_part;
    *along = *motion;
    along->bone_or_part = of;
}
} // namespace

bool hud_cycle_carried(IKinematicsAnimated& model, const MotionID& motion, const hud_takeover how)
{
    if (how != hud_takeover::by_kind)
        return how == hud_takeover::carried;
    CMotionDef* const def = model.LL_GetMotionDef(motion);
    return def && !def->StopAtEnd();
}

float hud_cycle_start(IKinematicsAnimated& model, const u16 part, const MotionID& motion, const BoneSet& counted)
{
    CMotionDef* const def = model.LL_GetMotionDef(motion);
    if (!def || def->StopAtEnd() || counted.empty())
        return 0.f;

    BlendRef leading;
    const u32 asked = part == BI_NONE ? 0 : part;
    for (u32 i = 0, count = model.LL_PartBlendsCount(asked); i < count; ++i)
    {
        const BlendRef blend = model.LL_PartBlend(asked, i);
        if (blend && (!leading || blend->blendAmount > leading->blendAmount))
            leading = blend;
    }
    if (!leading || (leading->stop_at_end && leading->timeCurrent >= leading->timeTotal - 2.f * SAMPLE_SPF))
        return 0.f;

    const u32 frames = model.LL_MotionFrames(motion);
    if (frames < 4)
        return 0.f;
    return model.LL_NearestMoment(motion, part, counted, 0.f, float(frames - 1) * SAMPLE_SPF);
}

BlendRef play_hud_cycle(pcstr name, IKinematicsAnimated& model, u16 part, const MotionID& motion, bool mix, float speed,
    float start, float within)
{
    CMotionDef* const def = model.LL_GetMotionDef(motion);
    if (!def)
        Msg("! [hud] [%s] has no motion of slot %u, number %u", name, u32(motion.slot), u32(motion.idx));
    R_ASSERT(def);
    if (mix && within >= 0.f)
    {
        const BlendRef carried = model.PlayCycle(part, motion, CycleStart{.seconds = start, .within = within});
        if (carried)
            carried->speed = def->Speed() * speed;
        return carried;
    }
    const BlendRef cycle = model.LL_PlayCycle(part, motion, mix, def->Accrue(), def->Falloff(), def->Speed() * speed,
        def->StopAtEnd(), nullptr, nullptr);
    // Start part way in. A scene that was interrupted half way through picks its opposite up
    // at the matching pose instead of snapping the hands back to the first frame.
    if (cycle && start > 0.f)
        cycle->timeCurrent = cycle->timeTotal > EPS_S ? _min(start, cycle->timeTotal - EPS_S) : start;
    return cycle;
}

hands_motion_files::hands_motion_files(const CInifile& settings, const CInifile* pda)
{
    const auto read = [](const CInifile& ini, pcstr section, const auto& take)
    {
        if (!ini.section_exist(section))
            return;
        for (const auto& [key, value] : ini.r_section(section).Data)
            if (key.size() && value.size())
                take(key, value);
    };
    if (pda)
    {
        read(*pda, "player_hud_extra_omf", [&](const shared_str&, const shared_str& file) { m_all.push_back(file); });
        read(*pda, "player_hud_extra_omf_variants",
            [&](const shared_str& part, const shared_str& file) { m_by_part.emplace_back(part, file); });
    }
    read(settings, "da_hud_animations",
        [&](const shared_str& model, const shared_str& files) { m_by_model.emplace_back(model, files); });
    Msg("* [hud-anim] motions added to the hands: %zu file(s) for all, %zu for some rigs, %zu line(s) for single models",
        m_all.size(), m_by_part.size(), m_by_model.size());
}

xr_vector<shared_str> hands_motion_files::of(pcstr visual) const
{
    string_path name;
    xr_strcpy(name, visual);
    xr_strlwr(name);
    if (pstr extension = strext(name))
        *extension = 0;

    xr_vector<shared_str> files;
    for (const auto& [part, file] : m_by_part)
        if (strstr(name, part.c_str()))
            files.push_back(file);
    if (files.empty())
        files = m_all;

    const pcstr model = name + (std::string_view(name).find_last_of("\\/") + 1);
    for (const auto& [named, file] : m_by_model)
    {
        if (xr_stricmp(model, named.c_str()))
            continue;
        if (!strchr(file.c_str(), '*'))
        {
            files.push_back(file);
            continue;
        }
        FS_FileSet found;
        FS.file_list(found, "$game_meshes$", FS_ListFiles, file.c_str());
        if (found.empty())
            Msg("! [hud-anim] no file of motions is like %s, asked for the hands %s", file.c_str(), model);
        for (const auto& one : found)
            files.emplace_back(one.name.c_str());
    }
    return files;
}

xr_vector<shared_str> hands_motions(pcstr visual)
{
    static const hands_motion_files files = []
    {
        string_path path;
        std::optional<CInifile> pda;
        if (FS.exist(path, "$game_config$", "dead_air_x64_pda3d.ltx"))
            pda.emplace(path);
        return hands_motion_files(*pSettings, pda ? &*pda : nullptr);
    }();
    return files.of(visual);
}

void hud_hands::take(pcstr name, IKinematicsAnimated* hands, IKinematicsAnimated* left_motions)
{
    *this = {};
    if (!hands || !left_motions)
        return;
    m_name = name;
    m_model = hands;
    m_left_motions = left_motions;
    // First-person cycles carry their own blend timing (a shot snaps in at once by design); the
    // world's minimum blend time stretched every shot cycle into a crossfade shorter than itself.
    m_model->LL_KeepAuthoredBlends();
    m_left_motions->LL_KeepAuthoredBlends();

    IKinematics& model = *m_model->dcast_PKinematics();
    const CPartition& parts = m_model->partitions();
    const u16 right_shoulder = shoulder(model, g_hands_bones->right_clavicle);
    if (const u16 part = part_with(parts, right_shoulder); part != BI_NONE)
        m_right_part = part;

    const u16 left_shoulder = shoulder(model, g_hands_bones->left_clavicle);
    if (left_shoulder == BI_NONE)
    {
        Msg("! [hud] hands [%s]: no left clavicle (%s, %s), the left arm goes with the right hand", name,
            g_hands_bones->left_clavicle[0].c_str(), g_hands_bones->left_clavicle[1].c_str());
        return;
    }
    m_left_arm = arm_below(model, left_shoulder);
    const auto hold = [&](const u16 bone)
    {
        const poses::LayerId layer = model.AddLayer({.bone = bone, .kind = poses::LayerKind::ModelPlace});
        m_held.push_back({bone, layer, Fidentity});
    };
    const u16 left_part = part_with(parts, left_shoulder);
    if (left_part != BI_NONE && bones_of(parts.part(left_part)) == m_left_arm)
    {
        m_left_part = left_part;
        hold(left_shoulder);
        return;
    }
    Msg("~ [hud] hands [%s]: the left arm is no part of the motions of its own, its %u bones are placed one by one", name,
        m_left_arm.count());
    m_left_arm.for_each(hold);
}

void hud_hands::stand(const Fmatrix& right_place, const Fmatrix& left_place)
{
    m_places[right] = right_place;
    m_places[left] = left_place;
    m_one_space = same_place(right_place, left_place);
    if (m_one_space)
        return;
    // About the origin of the right hand: far from the middle of the level the places have no digits left for the way
    // from one hand to the other.
    Fmatrix from = left_place, to = right_place;
    from.c.sub(right_place.c);
    to.c.set(0.f, 0.f, 0.f);
    m_left_to_right.mul_43(Fmatrix().invert(to), from);
}

Fmatrix hud_hands::bone_place(u8 hand, u16 bone) const
{
    Fmatrix in_world;
    in_world.mul(place(hand), (hand == left ? m_left_motions : m_model)->dcast_PKinematics()->LL_GetTransform(bone));
    return in_world;
}

void hud_hands::play(u8 hand, const MotionID& motion, bool mix, float speed, float start, float within)
{
    if (hand != right)
    {
        for (u16 part = 0; part < m_left_motions->partitions().count(); ++part)
            play_hud_cycle(m_name.c_str(), *m_left_motions, part, motion, mix, speed, start, within);
        if (m_left_part != BI_NONE)
            play_hud_cycle(m_name.c_str(), *m_model, m_left_part, motion, mix, speed, start, within);
    }
    if (hand != left)
    {
        for (u16 part = 0; part < m_model->partitions().count(); ++part)
            if (part != m_left_part)
                play_hud_cycle(m_name.c_str(), *m_model, part, motion, mix, speed, start, within);
    }
}

void hud_hands::follow_right()
{
    for (u32 i = 0, count = m_model->LL_PartBlendsCount(m_right_part); i < count; ++i)
    {
        const BlendRef motion = m_model->LL_PartBlend(m_right_part, i);
        if (!motion)
            continue;
        for (u16 part = 0; part < m_model->partitions().count(); ++part)
            if (part != m_right_part)
                play_along(*m_model, part, motion);
        for (u16 part = 0; part < m_left_motions->partitions().count(); ++part)
            play_along(*m_left_motions, part, motion);
    }
    // They are in it with all their weight at this very moment.
    m_model->dcast_PKinematics()->CalculateBones_Invalidate();
    m_left_motions->dcast_PKinematics()->CalculateBones_Invalidate();
}

float hud_hands::cycle_start(u8 hand, const MotionID& motion) const
{
    if (hand == left)
        return hud_cycle_start(*m_left_motions, m_left_part != BI_NONE ? m_left_part : m_right_part, motion, m_left_arm);
    const BoneSet shown = m_model->dcast_PKinematics()->LL_GetBonesVisible();
    return hud_cycle_start(*m_model, m_right_part, motion, shown - m_left_arm);
}

void hud_hands::advance()
{
    m_model->UpdateTracks();
    m_left_motions->UpdateTracks();
}

void hud_hands::find_arms()
{
    static_assert(std::tuple_size_v<ArmNames> == reaching_arm::joints);
    IKinematics& model = *m_model->dcast_PKinematics();
    xr_vector<Fmatrix> bind;
    model.LL_GetBindTransform(bind);
    for (const ArmNames* const arm : {&g_hands_bones->right_arm, &g_hands_bones->left_arm})
    {
        reaching_arm found{};
        for (size_t i = 0; i < reaching_arm::joints; ++i)
        {
            const pcstr name = (*arm)[i].c_str();
            const u16 bone = model.LL_BoneID(name);
            found.bones[i] = bone != BI_NONE ?
                bone :
                model.LL_BoneID(xr_string(g_hands_bones->arm_beginning.c_str()).append(name).c_str());
            if (found.bones[i] == BI_NONE)
            {
                m_arms.clear();
                return;
            }
        }
        found.shape = limbs::shape_of({bind[found.bones[0]], bind[found.bones[1]], bind[found.bones[2]]}, PI);
        m_arms.push_back(found);
    }
    for (reaching_arm& arm : m_arms)
        for (size_t i = 0; i < reaching_arm::joints; ++i)
            arm.layers[i] = model.AddLayer({.bone = arm.bones[i], .kind = poses::LayerKind::ModelPlace, .weight = 0.f});
}

void hud_hands::reach(const Fvector& right_way, const Fvector& left_way)
{
    if (!m_model)
        return;
    if (m_arms.empty())
        find_arms();
    if (m_arms.empty())
        return;
    m_arms[right].way = right_way;
    m_arms[left].way = left_way;
}

void hud_hands::reach_no_more()
{
    for (reaching_arm& arm : m_arms)
        for (poses::LayerId& layer : arm.layers)
            m_model->dcast_PKinematics()->RemoveLayer(layer);
    m_arms.clear();
}

// The pose is that of the motions: the arms are bent from it, and it is made once more.
void hud_hands::bend_arms()
{
    IKinematics& model = *m_model->dcast_PKinematics();
    for (const reaching_arm& arm : m_arms)
    {
        limbs::Joints joints{
            model.LL_GetTransform(arm.bones[0]), model.LL_GetTransform(arm.bones[1]), model.LL_GetTransform(arm.bones[2])};
        Fmatrix goal = joints.ankle;
        goal.c.add(arm.way);
        limbs::reach(joints, arm.shape, goal);
        const Fmatrix* const places[] = {&joints.hip, &joints.knee, &joints.ankle};
        for (size_t i = 0; i < reaching_arm::joints; ++i)
        {
            model.SetLayer(arm.layers[i], *places[i]);
            model.WeighLayer(arm.layers[i], 1.f);
        }
    }
    model.CalculateBones_Invalidate();
    model.CalculateBones(TRUE);
}

void hud_hands::pose()
{
    advance();
    IKinematics& model = *m_model->dcast_PKinematics();
    for (const reaching_arm& arm : m_arms)
        for (const poses::LayerId layer : arm.layers)
            model.WeighLayer(layer, 0.f);
    IKinematics& left_hand = *m_left_motions->dcast_PKinematics();
    left_hand.CalculateBones(TRUE);
    bool moved = false;
    for (held_bone& held : m_held)
    {
        Fmatrix stands = left_hand.LL_GetTransform(held.bone);
        if (!m_one_space)
            stands.mulA_43(m_left_to_right);
        if (same_place(stands, held.place))
            continue;
        held.place = stands;
        model.SetLayer(held.layer, stands);
        moved = true;
    }
    // A pose of this moment may have been made with the places before.
    if (moved || !m_arms.empty())
        model.CalculateBones_Invalidate();
    model.CalculateBones(TRUE);
    if (!m_arms.empty())
        bend_arms();
}
