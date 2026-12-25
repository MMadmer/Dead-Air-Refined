// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "item/da_hud_hands.h"

#include "xrCore/Animation/Motion.hpp"

#include <optional>
#include <string_view>
#include "xrCore/MotionFlags.h"

int g_hud_cycle_match = 1;

namespace
{
bool same_place(const Fmatrix& a, const Fmatrix& b) { return !memcmp(&a, &b, sizeof(Fmatrix)); }

// A shoulder by the names the rigs give it.
u16 shoulder(IKinematics& model, pcstr name, pcstr long_name)
{
    const u16 bone = model.LL_BoneID(name);
    return bone != BI_NONE ? bone : model.LL_BoneID(long_name);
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

void hud_pose_trail::capture(IKinematics& model, const BoneSet& moved, const Fmatrix& back)
{
    const u16 n = model.LL_BoneCount();
    // twice in a frame only refreshes the frame's pose
    if (frame != Device.dwFrame)
    {
        now.swap(before);
        dt = Device.fTimeDelta;
        frame = Device.dwFrame;
    }
    now.resize(n);
    for (u16 i = 0; i < n; ++i)
    {
        now[i] = model.LL_GetTransform(i).c;
        if (moved.test(i))
            back.transform_tiny(now[i]);
    }
}

float match_cycle_start(IKinematicsAnimated& model, const MotionID& motion, float speed, const hud_pose_trail& trail,
    const BoneSet& counted, u16 but)
{
    const CMotionDef* def = model.LL_GetMotionDef(motion);
    if (!g_hud_cycle_match || !def || (def->flags & esmStopAtEnd))
        return 0.f;
    const CBlend* leading = nullptr;
    for (u32 part = 0; part < MAX_PARTS; ++part)
    {
        for (u32 i = 0; part != but && i < model.LL_PartBlendsCount(part); ++i)
        {
            const CBlend* const blend = model.LL_PartBlend(part, i).get();
            if (blend && blend->playing && (!leading || blend->blendAmount > leading->blendAmount))
                leading = blend;
        }
    }
    if (!leading || leading->stop_at_end || leading->motionID == motion)
        return 0.f;

    const u16 n = model.dcast_PKinematics()->LL_BoneCount();
    const u32 count = model.LL_MotionFrames(motion);
    if (count < 4 || trail.now.size() != n || counted.empty())
        return 0.f;

    // how far the pose is, and the motion over a tenth of a second
    const float rate = SAMPLE_FPS * def->Speed() * speed;
    constexpr float tau = 0.1f;
    const bool moving = trail.before.size() == n && trail.dt > EPS_S;
    xr_vector<Fmatrix> cur(n), next(n);
    model.LL_MotionPose(motion, 0.f, cur);
    float best = flt_max, first = 0.f;
    u32 best_frame = 0;
    for (u32 f = 0; f + 1 < count; ++f)
    {
        model.LL_MotionPose(motion, float(f + 1) / SAMPLE_FPS, next);
        float cost = 0.f;
        counted.for_each([&](const u16 b)
        {
            if (b >= n)
                return;
            cost += cur[b].c.distance_to_sqr(trail.now[b]);
            if (moving)
            {
                Fvector v_new, v_now;
                v_new.sub(next[b].c, cur[b].c).mul(rate);
                v_now.sub(trail.now[b], trail.before[b]).div(trail.dt);
                cost += tau * tau * v_new.distance_to_sqr(v_now);
            }
        });
        if (cost < best)
            best = cost, best_frame = f;
        if (!f)
            first = cost;
        cur.swap(next);
    }

    if (g_hud_cycle_match > 1)
        Msg("* [hud-cycle] frame %u of %u, cost %.6f (frame 0: %.6f)", best_frame, count, best, first);
    return float(best_frame) / SAMPLE_FPS;
}

BlendRef play_hud_cycle(pcstr name, IKinematicsAnimated& model, u16 part, const MotionID& motion, bool mix, float speed,
    float start)
{
    CMotionDef* const def = model.LL_GetMotionDef(motion);
    if (!def)
        Msg("! [hud] [%s] has no motion of slot %u, number %u", name, u32(motion.slot), u32(motion.idx));
    R_ASSERT(def);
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
    const u16 right_shoulder = shoulder(model, "r_clavicle", "bip01_r_clavicle");
    if (const u16 part = part_with(parts, right_shoulder); part != BI_NONE)
        m_right_part = part;

    const u16 left_shoulder = shoulder(model, "l_clavicle", "bip01_l_clavicle");
    if (left_shoulder == BI_NONE)
    {
        Msg("! [hud] hands [%s]: no left clavicle (l_clavicle, bip01_l_clavicle), the left arm goes with the right hand", name);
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
    m_right_to_left.invert(m_left_to_right);
}

Fmatrix hud_hands::bone_place(u8 hand, u16 bone) const
{
    Fmatrix in_world;
    in_world.mul(place(hand), (hand == left ? m_left_motions : m_model)->dcast_PKinematics()->LL_GetTransform(bone));
    return in_world;
}

void hud_hands::play(u8 hand, const MotionID& motion, bool mix, float speed, float start)
{
    if (hand != right)
    {
        for (u16 part = 0; part < m_left_motions->partitions().count(); ++part)
            play_hud_cycle(m_name.c_str(), *m_left_motions, part, motion, mix, speed, start);
        if (m_left_part != BI_NONE)
            play_hud_cycle(m_name.c_str(), *m_model, m_left_part, motion, mix, speed, start);
    }
    if (hand != left)
    {
        for (u16 part = 0; part < m_model->partitions().count(); ++part)
            if (part != m_left_part)
                play_hud_cycle(m_name.c_str(), *m_model, part, motion, mix, speed, start);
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

float hud_hands::cycle_start(u8 hand, const MotionID& motion, float speed) const
{
    if (hand == left)
        return match_cycle_start(*m_left_motions, motion, speed, m_trail, m_left_arm);
    const BoneSet shown = m_model->dcast_PKinematics()->LL_GetBonesVisible();
    return match_cycle_start(*m_model, motion, speed, m_trail, hand == both ? shown : shown - m_left_arm, m_left_part);
}

void hud_hands::advance()
{
    m_model->UpdateTracks();
    m_left_motions->UpdateTracks();
}

void hud_hands::pose()
{
    advance();
    IKinematics& model = *m_model->dcast_PKinematics();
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
    if (moved)
        model.CalculateBones_Invalidate();
    model.CalculateBones(TRUE);
    if (m_one_space)
        m_trail.capture(model);
    else
        m_trail.capture(model, m_left_arm, m_right_to_left);
}
