//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonAnimated.h"

#include "ModelRest.h"
#include "MotionSets.h"
#include "SkeletonX.h"
#include "xrCore/Animation/AnimationBlendSettings.hpp"
#include "xrCore/FMesh.hpp"
#include "xrCore/Threading/ScopeLock.hpp"
#include "xrXms/xms_assets.h"
#include "xrCore/xr_token.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace xray::render
{
namespace
{
constexpr float full_shares[MAX_CHANNELS]{1.f, 1.f, 1.f, 1.f};

// configs\engine\motion_change.ltx.
struct MotionChange
{
    u32 longest_step;
    float speed_span, end_is_fresh, least_amount;

    void Read(const Tuning::Section& in)
    {
        in(longest_step, "longest_step", 1);
        in(speed_span, "speed_span", EPS_L);
        in(end_is_fresh, "end_is_fresh");
        in(least_amount, "least_amount", 0.f, 1.f);
    }
};
const Tuning::Table<MotionChange> g_motion_change{"engine_motion_change"};

struct HingeLimits
{
    float bound_within, turns_over;

    void Read(const Tuning::Section& in)
    {
        in(bound_within, "bound_within");
        in(turns_over, "turns_over");
    }
};
const Tuning::Table<HingeLimits> g_hinge_limits{"engine_motion_change_hinge"};

struct NearestMoment
{
    float least_left, speeds_count, nearest_poses, farthest_poses;

    void Read(const Tuning::Section& in)
    {
        in(least_left, "least_left");
        in(speeds_count, "speeds_count");
        in(nearest_poses, "nearest_poses", EPS_L);
        in(farthest_poses, "farthest_poses", nearest_poses);
    }
};
const Tuning::Table<NearestMoment> g_nearest_moment{"engine_motion_change_moment"};

// A knee and an elbow as the limits of their joints tell them: they turn about an axis by more than some eighty degrees,
// nearly all of it to one side of where the model is bound.
poses::Hinge hinge_of(const CBoneData& bone)
{
    const float nearly_bound = g_hinge_limits->bound_within;
    float widest = g_hinge_limits->turns_over;
    poses::Hinge hinge;
    if (bone.IK_data.type != jtJoint)
        return hinge;
    for (u8 axis = 0; axis < 3; ++axis)
    {
        const Fvector2& limit = bone.IK_data.limits[axis].limit;
        const bool up = _abs(limit.y) < nearly_bound, down = _abs(limit.x) < nearly_bound;
        if (up == down || !(limit.y - limit.x > widest))
            continue;
        widest = limit.y - limit.x;
        hinge = {axis, up ? 1.f : -1.f, up ? limit.y : limit.x};
    }
    return hinge;
}
} // namespace

// Motion control
void CKinematicsAnimated::begin_on(const BoneSet& bones, const BlendRef& motion)
{
    for (size_t i = 0, count = m_areas.size(); i < count; ++i)
    {
        const BoneSet inside = m_areas[i].bones & bones;
        if (inside.empty())
            continue;
        if (Area rest = m_areas[i]; inside != rest.bones)
        {
            rest.bones = rest.bones - bones;
            m_areas[i].bones = inside;
            m_areas.push_back(rest);
        }
        auto& motions = m_areas[i].motions;
        if (motions.size() == MAX_BLENDED)
        {
            if (motion->fall_at_end)
                continue;
            motions.erase(std::min_element(motions.begin(), motions.end(),
                [](const BlendRef& a, const BlendRef& b) { return a->blendAmount < b->blendAmount; }));
        }
        motions.push_back(motion);
    }
    join_areas();
}

// Nothing reads the motion any more.
void CKinematicsAnimated::leave(const BlendRef& motion)
{
    for (Area& area : m_areas)
    {
        if (BlendRef* const at = std::find(area.motions.begin(), area.motions.end(), motion); at != area.motions.end())
            area.motions.erase(at);
    }
}

void CKinematicsAnimated::end(const BlendRef& motion)
{
    leave(motion);
    join_areas();
    if (m_blend_destroy_callback)
        m_events.push_back({motion, true});
    motion.give_back();
}

// The areas that came to the same motions become one.
void CKinematicsAnimated::join_areas()
{
    for (size_t i = 0; i < m_areas.size(); ++i)
    {
        for (size_t j = m_areas.size() - 1; j > i; --j)
        {
            if (!std::ranges::equal(m_areas[i].motions, m_areas[j].motions))
                continue;
            m_areas[i].bones |= m_areas[j].bones;
            m_areas.erase(m_areas.begin() + j);
        }
    }
}

u32 CKinematicsAnimated::LL_PartBlendsCount(u32 bone_part_id)
{
    VERIFY(bone_part_id < MAX_PARTS);
    ScopeLock lock(&m_pose_lock);
    return u32(m_cycles[bone_part_id].size());
}
BlendRef CKinematicsAnimated::LL_PartBlend(u32 bone_part_id, u32 n)
{
    VERIFY(bone_part_id < MAX_PARTS);
    ScopeLock lock(&m_pose_lock);
    const xr_vector<BlendRef>& cycles = m_cycles[bone_part_id];
    return n < cycles.size() ? cycles[n] : BlendRef{};
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
MotionID CKinematicsAnimated::LL_MotionID(LPCSTR B)
{
    MotionID motion_ID;
    for (int k = int(m_rig->slots.size()) - 1; k >= 0; --k)
    {
        shared_motions* s_mots = &m_rig->slots[k].motions;
        accel_map::iterator I = s_mots->motion_map()->find(pstr(B));
        if (I != s_mots->motion_map()->end())
        {
            motion_ID.set(u16(k), I->second);
            break;
        }
    }
    return motion_ID;
}
u16 CKinematicsAnimated::LL_PartID(LPCSTR B)
{
    if (!m_rig)
        return BI_NONE;
    for (u16 id = 0; id < MAX_PARTS; id++)
    {
        const CPartDef& P = m_rig->parts.part(id);
        if (!P.Name)
            continue;
        if (0 == xr_stricmp(B, P.Name.c_str()))
            return id;
    }
    return BI_NONE;
}

// cycles
MotionID CKinematicsAnimated::ID_Cycle_Safe(LPCSTR N)
{
    MotionID motion_ID;
    for (int k = int(m_rig->slots.size()) - 1; k >= 0; --k)
    {
        shared_motions* s_mots = &m_rig->slots[k].motions;
        accel_map::const_iterator I = s_mots->cycle()->find(pstr(N));
        if (I != s_mots->cycle()->end())
        {
            motion_ID.set(u16(k), I->second);
            break;
        }
    }
    return motion_ID;
}
MotionID CKinematicsAnimated::ID_Cycle(shared_str N)
{
    MotionID motion_ID = ID_Cycle_Safe(N);
    R_ASSERT3(motion_ID.valid(), "! MODEL: can't find cycle: ", N.c_str());
    return motion_ID;
}
MotionID CKinematicsAnimated::ID_Cycle_Safe(shared_str N)
{
    MotionID motion_ID;
    for (int k = int(m_rig->slots.size()) - 1; k >= 0; --k)
    {
        shared_motions* s_mots = &m_rig->slots[k].motions;
        accel_map::const_iterator I = s_mots->cycle()->find(N);
        if (I != s_mots->cycle()->end())
        {
            motion_ID.set(u16(k), I->second);
            break;
        }
    }
    return motion_ID;
}
MotionID CKinematicsAnimated::ID_Cycle(LPCSTR N)
{
    MotionID motion_ID = ID_Cycle_Safe(N);
    R_ASSERT3(motion_ID.valid(), "! MODEL: can't find cycle: ", N);
    return motion_ID;
}

const BlendRef* CKinematicsAnimated::shown_cycle(const u16 part) const
{
    const auto shown = std::ranges::find_if(m_cycles[part], [](const BlendRef& cycle) {
        return cycle->channel == 0 && cycle->blend_state() == CBlend::eAccrue;
    });
    return shown != m_cycles[part].end() ? &*shown : nullptr;
}

bool CKinematicsAnimated::is_read(const BlendRef& motion) const
{
    return std::ranges::any_of(
        m_areas, [&motion](const Area& area) { return std::ranges::find(area.motions, motion) != area.motions.end(); });
}

void CKinematicsAnimated::show(const u16 part, const BoneSet& bones, const float ahead, BoneKey* keys) const
{
    poses::PlayedMotion motions[MAX_BLENDED];
    size_t count = 0;
    for (const BlendRef& cycle : m_cycles[part])
        if (cycle->channel == 0 && count < MAX_BLENDED && is_read(cycle))
            motions[count++] = played(cycle, ahead);
    poses::mix_first({.motions = {motions, count}, .channel_shares = m_channel_shares,
        .bound = m_rig->bound.data(), .layers = m_layers.all(), .carried = carried(part, ahead)}, bones, keys);
}

// One that stops and is at its end, or nearly so, tells it by the way it came there.
CKinematicsAnimated::Going CKinematicsAnimated::going(const u16 part, const float seconds) const
{
    if (const BlendRef* const shown = shown_cycle(part))
    {
        const CBlend& cycle = **shown;
        const float pace = _abs(cycle.speed);
        if (cycle.playing && cycle.stop_at_end && pace > EPS_S && cycle.rests < g_motion_change->end_is_fresh)
        {
            const float left = (cycle.speed > 0.f ? cycle.last() - cycle.timeCurrent : cycle.timeCurrent) / pace;
            if (left < seconds)
                return {-cycle.rests - seconds, -cycle.rests};
        }
    }
    return {0.f, seconds};
}

// The part is carried on from what its cycles show, and the one that comes finds that pose in its way instead of them.
// The effects go on over either.
void CKinematicsAnimated::carry(const u16 part, const poses::PlayedMotion& comes, const float falloff)
{
    const poses::GivingWay before = m_giving_way[part];
    // How much is seen of the cycle that gives way to none, and of all. Where the files tell the blends there are others.
    float weight = 0.f, whole = before.weight();
    for (const BlendRef& cycle : m_cycles[part])
    {
        // Nobody saw a cycle yet that began at this very moment.
        if (cycle->channel != 0 || cycle->blendAmount <= EPS_S || !is_read(cycle))
            continue;
        const float amount = AnimationBlend::ApplyCurve(cycle->blendAmount, cycle->blendPower);
        whole += amount;
        if (cycle->blend_state() == CBlend::eAccrue)
            weight += amount;
    }
    if (whole > 0.f)
    {
        // Interrupted half way in, a cycle gives way in half the time. One that is alone on the part is all of the pose.
        // Those that interrupt one another before any of them is seen leave no less than that for the last one to come in.
        const poses::GivingWay gives_way{
            std::max({before.amount(), fis_zero(whole) ? 1.f : weight / whole, g_motion_change->least_amount}), falloff};

        const BoneSet& bones = m_rig->part_bones[part];
        BoneKey now[BoneSet::capacity], was[BoneSet::capacity], will[BoneSet::capacity], begins[BoneSet::capacity];
        show(part, bones, 0.f, now);
        const auto at = [&](const float ahead, BoneKey* keys) -> const BoneKey* {
            if (ahead == 0.f)
                return now;
            show(part, bones, ahead, keys);
            return keys;
        };
        const float speed_span = g_motion_change->speed_span;
        const Going moments = going(part, speed_span);
        poses::mix_first({.motions = {&comes, 1}, .channel_shares = full_shares, .bound = m_rig->bound.data()}, bones, begins);
        const poses::Taken taken{.now = now, .before = at(moments.before, was), .after = at(moments.after, will),
            .seconds = speed_span, .comes = begins, .gives_way = gives_way.left(), .bound = m_rig->bound.data(),
            .hinges = m_rig->hinges.data()};
        m_carried.resize(LL_BoneCount());
        poses::carry_on(bones, taken, m_carried.data());
        m_giving_way[part] = gives_way;
    }
    for (const BlendRef& cycle : m_cycles[part])
        if (cycle->channel == 0)
            leave(cycle);
}

// What gives way to another motion comes to no end of its own.
void CKinematicsAnimated::fade(const u16 part, const float falloff)
{
    m_giving_way[part].hasten(falloff);
    for (const BlendRef& motion : m_cycles[part])
    {
        if (motion->channel != 0)
            continue;
        motion->set_falloff_state();
        motion->blendFalloff = falloff;
        motion->end_untold = false;
        if (motion->stop_at_end)
            motion->stop_at_end_callback = false;
    }
}
void CKinematicsAnimated::close(const u16 part, const u8 channels)
{
    if (channels & 1 << 0)
        m_giving_way[part] = {};
    std::erase_if(m_cycles[part], [&](const BlendRef& motion) {
        if (!(channels & 1 << motion->channel))
            return false;
        end(motion);
        return true;
    });
}
void CKinematicsAnimated::LL_CloseCycle(u16 part, u8 mask_channel /*= (1<<0)*/)
{
    if (part >= MAX_PARTS)
        return;

    ScopeLock lock(&m_pose_lock);
    close(part, mask_channel);
    tell();
}

// The AI layer hands motion ids across the DLL boundary, and a stale or never-valid one
// (ID_Cycle_Safe result used unchecked, ids cached across a visual change) indexes the motions
// far out of bounds; the garbage then explodes inside shared_motions::motion_def - the top
// crash signature of the combat reports. The same hole exists upstream, so refuse the id
// loudly here instead of dereferencing garbage.
bool CKinematicsAnimated::motion_id_usable(MotionID motion_ID, pcstr caller)
{
    if (motion_ID.valid() && motion_ID.slot < m_rig->slots.size() &&
        motion_ID.idx < m_rig->slots[motion_ID.slot].motions.motion_defs()->size())
        return true;

    Msg("! MODEL: %s rejected motion id [slot %u, idx %u]: visual has %zu slot(s)", caller,
        u32(motion_ID.slot), u32(motion_ID.idx), m_rig->slots.size());
    return false;
}

float CKinematicsAnimated::get_animation_length(MotionID motion_ID)
{
    if (!motion_id_usable(motion_ID, "get_animation_length"))
        return 0.f;

    const CMotionDef* const def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    return float(LL_MotionFrames(motion_ID)) * SAMPLE_SPF / def->Speed();
}

u32 CKinematicsAnimated::LL_MotionFrames(MotionID id)
{
    return motion_id_usable(id, "LL_MotionFrames") ? m_rig->slots[id.slot].motions.clips().frames(id.idx) : 0;
}

void CKinematicsAnimated::IBlendSetup(CBlend& B, const u16 part, const CycleOrder& order, const float begins, const float accrue)
{
    VERIFY(order.channel < MAX_CHANNELS);
    B.set_accrue_state();
    B.blendAmount = order.mixed ? EPS_S : 1.f;
    B.blendPower = 1;
    B.speed = order.speed;
    B.motionID = order.motion;
    B.timeCurrent = begins;
    B.timeTotal = float(LL_MotionFrames(order.motion)) * SAMPLE_SPF;
    B.blendAccrue = accrue;
    // Previous cycles consume falloff; the new cycle only accrues.
    B.blendFalloff = 0;
    B.bone_or_part = part;
    B.stop_at_end = order.stops;
    B.playing = true;
    B.stop_at_end_callback = true;
    B.in_place = order.start.in_place;
    B.Callback = order.callback;
    B.CallbackParam = order.parameter;

    B.channel = order.channel;
    B.fall_at_end = B.stop_at_end && (order.channel > 1);
}
void CKinematicsAnimated::IFXBlendSetup(
    CBlend& B, MotionID motion_ID, float blendAccrue, float blendFalloff, float Power, float Speed, u16 bone)
{
    B.effect = true;
    B.set_accrue_state();
    B.blendAmount = EPS_S;
    B.blendAccrue = blendAccrue;
    B.blendFalloff = blendFalloff;
    B.blendPower = Power;
    B.speed = Speed;
    B.motionID = motion_ID;
    B.timeCurrent = 0;
    B.timeTotal = float(LL_MotionFrames(motion_ID)) * SAMPLE_SPF;
    B.bone_or_part = bone;

    B.playing = true;
}
BlendRef CKinematicsAnimated::play(const u16 part, const CycleOrder& order)
{
    // validate and unroll
    const MotionID id = order.motion;
    if (!id.valid())
        return {};
    if (BI_NONE == part)
    {
        for (u16 i = 0; i < MAX_PARTS; i++)
            play(i, order);
        return {};
    }
    if (part >= MAX_PARTS)
        return {};
    if (!m_rig->parts.part(part).Name)
        return {};
    if (!motion_id_usable(id, "LL_PlayCycle"))
        return {};
    // Before the player's eyes a model keeps the motion it has rather than let a limb fall back to where it is bound.
    const BoneSet& untold = m_rig->slots[id.slot].untold;
    if (m_authored_blends && (untold.test(LL_GetBoneRoot()) || !(untold & m_rig->part_bones[part]).empty()))
        return {};

    // The moment it begins at: a loop goes round, one that stops has nothing past its ends.
    const float last = _max(float(LL_MotionFrames(id)) * SAMPLE_SPF - (SAMPLE_SPF + EPS), 0.f);
    float begins = 0.f;
    if (const float asked = order.start.seconds; last > 0.f && _valid(asked))
        begins = clampr(order.stops ? asked : asked - std::floor(asked / last) * last, 0.f, last);

    CycleOrder begun = order;
    float falloff;
    if (const float within = order.start.within; within >= 0.f)
    {
        begun.mixed = order.mixed && within > EPS_L;
        begun.accrue = falloff = begun.mixed ? AnimationBlend::RateFromTime(within) : AnimationBlend::CutRate;
    }
    else
    {
        float effective_minimum_time = m_authored_blends ? 0.f : AnimationBlend::g_min_time;
        const float absolute_speed = _abs(order.speed);
        if (effective_minimum_time > 0.f && order.stops && absolute_speed > EPS_S)
        {
            const float playable_time = (order.speed > 0.f ? last - begins : last) / absolute_speed;
            if (playable_time > EPS_S)
                effective_minimum_time = _min(effective_minimum_time, playable_time);
        }

        // A cut also drops the cycles it replaces at once, whatever falloff the file gives.
        const bool cut = order.accrue <= 0.f && effective_minimum_time <= 0.f;
        begun.accrue = AnimationBlend::ApplyMinimumTime(order.accrue, effective_minimum_time);
        falloff = cut ? AnimationBlend::CutRate : AnimationBlend::ApplyMinimumTime(order.falloff, effective_minimum_time);
    }

    // Its way is known before it is shown, or the body would leap to its place once a job has measured it.
    if (order.start.in_place && LL_Legs())
        m_rig->gaits.now(id.val(), [&] { return gait_source(id); });

    ScopeLock lock(&m_pose_lock);
    // Nothing on the part hides the first moment of it.
    if (!begun.mixed ||
        std::ranges::none_of(m_cycles[part], [&](const BlendRef& other) { return other->channel == order.channel; }))
        CalculateBones_Invalidate();
    // Process old cycles and create _new_
    if (order.channel == 0)
    {
        if (!begun.mixed)
            close(part, 1 << 0);
        else
        {
            if (!m_authored_blends || order.start.within >= 0.f)
            {
                poses::PlayedMotion comes = m_rig->played(id, begins);
                if (order.start.in_place)
                    comes.taken_out = way_over_ground(id, begins, part);
                carry(part, comes, falloff);
            }
            fade(part, falloff);
        }
    }
    catch_up();
    const BlendRef motion = BlendRef::take();

    IBlendSetup(*motion, part, begun, begins, begun.accrue);
    begin_on(m_rig->part_bones[part], motion);
    m_cycles[part].push_back(motion);
    tell();
    return motion;
}
BlendRef CKinematicsAnimated::LL_PlayCycle(u16 part, MotionID motion_ID, BOOL bMixing, float blendAccrue,
    float blendFalloff, float Speed, BOOL noloop, PlayCallback Callback, void* CallbackParam, u8 channel /*=0*/)
{
    return play(part, {.motion = motion_ID, .mixed = !!bMixing, .accrue = blendAccrue, .falloff = blendFalloff,
        .speed = Speed, .stops = !!noloop, .callback = Callback, .parameter = CallbackParam, .channel = channel});
}
BlendRef CKinematicsAnimated::LL_PlayCycle(
    u16 part, MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, void* CallbackParam, u8 channel /*=0*/)
{
    if (!motion_id_usable(motion_ID, "LL_PlayCycle"))
        return {};
    CMotionDef* m_def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    VERIFY(m_def);
    return LL_PlayCycle(part, motion_ID, bMixIn, m_def->Accrue(), m_def->Falloff(), m_def->Speed(), m_def->StopAtEnd(),
        Callback, CallbackParam, channel);
}
BlendRef CKinematicsAnimated::PlayCycle(
    LPCSTR N, BOOL bMixIn, PlayCallback Callback, void* CallbackParam, u8 channel /*= 0*/)
{
    MotionID motion_ID = ID_Cycle(N);
    R_ASSERT3_CURE(motion_ID.valid(), "! MODEL: can't find cycle:", N, { return {}; });
    return PlayCycle(motion_ID, bMixIn, Callback, CallbackParam, channel);
}
BlendRef CKinematicsAnimated::PlayCycle(
    MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, void* CallbackParam, u8 channel /*= 0*/)
{
    if (!motion_id_usable(motion_ID, "PlayCycle"))
        return {};
    CMotionDef* m_def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    VERIFY(m_def);
    return LL_PlayCycle(m_def->bone_or_part, motion_ID, bMixIn, m_def->Accrue(), m_def->Falloff(), m_def->Speed(),
        m_def->StopAtEnd(), Callback, CallbackParam, channel);
}

BlendRef CKinematicsAnimated::PlayCycle(
    u16 partition, MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, void* CallbackParam, u8 channel /*= 0*/)
{
    if (!motion_id_usable(motion_ID, "PlayCycle(partition)"))
        return {};
    CMotionDef* m_def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    VERIFY(m_def);
    return LL_PlayCycle(partition, motion_ID, bMixIn, m_def->Accrue(), m_def->Falloff(), m_def->Speed(),
        m_def->StopAtEnd(), Callback, CallbackParam, channel);
}

BlendRef CKinematicsAnimated::PlayCycle(u16 partition, MotionID motion_ID, const CycleStart& start, PlayCallback Callback,
    void* CallbackParam, u8 channel /*= 0*/)
{
    if (!motion_id_usable(motion_ID, "PlayCycle(start)"))
        return {};
    CMotionDef* const def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    return play(partition == BI_NONE ? def->bone_or_part : partition, {.motion = motion_ID, .mixed = true,
        .accrue = def->Accrue(), .falloff = def->Falloff(), .speed = def->Speed(), .stops = def->StopAtEnd(),
        .callback = Callback, .parameter = CallbackParam, .channel = channel, .start = start});
}

// fx'es
MotionID CKinematicsAnimated::ID_FX_Safe(LPCSTR N)
{
    MotionID motion_ID;
    for (int k = int(m_rig->slots.size()) - 1; k >= 0; --k)
    {
        shared_motions* s_mots = &m_rig->slots[k].motions;
        accel_map::iterator I = s_mots->fx()->find(pstr(N));
        if (I != s_mots->fx()->end())
        {
            motion_ID.set(u16(k), I->second);
            break;
        }
    }
    return motion_ID;
}
MotionID CKinematicsAnimated::ID_FX(LPCSTR N)
{
    MotionID motion_ID = ID_FX_Safe(N);
    R_ASSERT3(motion_ID.valid(), "! MODEL: can't find FX: ", N);
    return motion_ID;
}
BlendRef CKinematicsAnimated::PlayFX(MotionID motion_ID, float power_scale)
{
    if (!motion_id_usable(motion_ID, "PlayFX"))
        return {};
    CMotionDef* m_def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    VERIFY(m_def);
    return LL_PlayFX(m_def->bone_or_part, motion_ID, m_def->Accrue(), m_def->Falloff(), m_def->Speed(),
        m_def->Power() * power_scale);
}
BlendRef CKinematicsAnimated::PlayFX(LPCSTR N, float power_scale)
{
    MotionID motion_ID = ID_FX(N);
    return PlayFX(motion_ID, power_scale);
}

// u16 part,u8 channel, MotionID motion_ID, BOOL  bMixing, float blendAccrue, float blendFalloff, float Speed, BOOL
// noloop, PlayCallback callback(), LPVOID CallbackParam)

BlendRef CKinematicsAnimated::LL_PlayFX(
    u16 bone, MotionID motion_ID, float blendAccrue, float blendFalloff, float Speed, float Power)
{
    if (!motion_id_usable(motion_ID, "LL_PlayFX"))
        return {};
    if (BI_NONE == bone)
        bone = iRoot;
    if (bone >= LL_BoneCount())
    {
        Msg("! MODEL: the effect [slot %u, idx %u] is for the bone %u, the model has %u", u32(motion_ID.slot),
            u32(motion_ID.idx), u32(bone), u32(LL_BoneCount()));
        return {};
    }
    ScopeLock lock(&m_pose_lock);
    if (m_effects.size() >= MAX_BLENDED)
        return {};

    catch_up();
    const BlendRef effect = BlendRef::take();
    IFXBlendSetup(*effect, motion_ID, blendAccrue, blendFalloff, Power, Speed, bone);
    BoneSet moved;
    for (const BoneTree::Joint& joint : m_tree->from(bone))
        moved.set(joint.bone);
    begin_on(moved, effect);

    m_effects.push_back(effect);
    tell();
    return effect;
}

void CKinematicsAnimated::LL_HoldTracks(const bool hold)
{
    ScopeLock lock(&m_pose_lock);
    m_tracks_held = hold;
}

void CKinematicsAnimated::advance(xr_vector<BlendRef>& motions, const float seconds)
{
    std::erase_if(motions, [&](const BlendRef& motion) {
        const CBlend::Step step = motion->advance(seconds);
        if (step == CBlend::Step::Ended && motion->Callback)
        {
            motion->end_untold = true;
            m_events.push_back({motion});
        }
        if (step == CBlend::Step::Gone)
            end(motion);
        return step == CBlend::Step::Gone;
    });
}

void CKinematicsAnimated::advance(const float seconds)
{
    Update_LastTime = Device.dwTimeGlobal;
    for (xr_vector<BlendRef>& cycles : m_cycles)
        advance(cycles, seconds);
    advance(m_effects, seconds);
    for (poses::GivingWay& pose : m_giving_way)
        pose = pose.after(seconds);
}

// The motions come to the moment of this frame.
void CKinematicsAnimated::catch_up()
{
    if (!m_tracks_held && Update_LastTime != Device.dwTimeGlobal)
        advance(float(std::min(Device.dwTimeGlobal - Update_LastTime, g_motion_change->longest_step)) / 1000.f);
}

void CKinematicsAnimated::tell()
{
    if (m_events.empty() || m_telling)
        return;
    if (poses::phase().reading())
    {
        poses::phase().settle_later(*this);
        return;
    }
    m_telling = true;
    // By number: the game starts and stops motions as it hears of an end.
    for (size_t i = 0; i < m_events.size(); ++i)
    {
        const Event event = m_events[i];
        if (event.gone)
        {
            if (m_blend_destroy_callback)
                m_blend_destroy_callback->BlendDestroy(event.motion);
        }
        else if (CBlend* const ended = event.motion.get(); ended && std::exchange(ended->end_untold, false))
            ended->Callback(ended);
    }
    m_events.clear();
    m_telling = false;
}

void CKinematicsAnimated::pose_settle()
{
    inherited::pose_settle();
    ScopeLock lock(&m_pose_lock);
    tell();
}

void CKinematicsAnimated::LL_AdvanceTracks(const float seconds)
{
    ScopeLock lock(&m_pose_lock);
    advance(seconds);
    tell();
}

void CKinematicsAnimated::UpdateTracks()
{
    ScopeLock lock(&m_pose_lock);
    catch_up();
    tell();
}

CKinematicsAnimated::~CKinematicsAnimated() { give_back_motions(); }

void CKinematicsAnimated::Release()
{
    xr_delete(m_rig);
    inherited::Release();
}

#define PCOPY(a) a = pFrom->a
void CKinematicsAnimated::Copy(CRenderVisual* P)
{
    inherited::Copy(P);

    CKinematicsAnimated* pFrom = (CKinematicsAnimated*)P;
    PCOPY(m_rig);

    IBlend_Startup();
}

void CKinematicsAnimated::Spawn()
{
    inherited::Spawn();

    IBlend_Startup();
    m_tracks_held = false;
    m_authored_blends = false;
}

// Whoever still holds a motion of it is to see that it is over, though the model may wait to be used again.
void CKinematicsAnimated::Depart()
{
    inherited::Depart();
    IBlend_Startup();
}

void CKinematicsAnimated::LL_SetChannelFactor(u16 channel, float factor)
{
    ScopeLock lock(&m_pose_lock);
    m_channel_shares[channel] = factor;
}
void CKinematicsAnimated::IBlend_Startup()
{
    give_back_motions();
    BoneSet all;
    for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
        all.set(bone);
    m_areas.assign(1, Area{all, {}});
    std::ranges::fill(m_giving_way, poses::GivingWay{});
    std::ranges::fill(m_channel_shares, 1.f);
}

void CKinematicsAnimated::give_back_motions()
{
    const auto over = [](xr_vector<BlendRef>& motions) {
        for (const BlendRef& motion : motions)
            motion.give_back();
        motions.clear();
    };
    std::ranges::for_each(m_cycles, over);
    over(m_effects);
    m_events.clear();
}

void CKinematicsAnimated::Rig::add(pcstr model, shared_motions&& motions, const vecBones& bones)
{
    MotionSlot& slot = slots.emplace_back();
    slot.motions = std::move(motions);
    for (const CBoneData* bone : bones)
        slot.untold.set(bone->GetSelfID());
    for (const shared_str& track : slot.motions.tracks())
    {
        const auto bone = std::ranges::find(bones, track, &CBoneData::name);
        slot.bones.push_back(bone == bones.end() ? ClipSet::nobody : (*bone)->GetSelfID());
        if (bone != bones.end())
            slot.untold.set((*bone)->GetSelfID(), false);
    }
    if (slot.untold.empty())
        return;
    const auto first = std::ranges::find_if(bones, [&](const CBoneData* bone) { return slot.untold.test(bone->GetSelfID()); });
    const u32 lacking = slot.untold.count();
    Msg("%c model [%s]: the motions of '%s' have no track for %u of its %zu bones, '%s' is the first of them",
        lacking == bones.size() ? '!' : '~', model, slot.motions.id().c_str(), lacking, bones.size(), (*first)->name.c_str());
}

// A module's description of the model sets the speed and the flags of the model's own motions as they are read
// (motions_value::load): the ones inside it and its own <model>.omf. A motion of another file would change for every model
// that uses that file, so it keeps its own.
void CKinematicsAnimated::check_described_motions(pcstr model_name) const
{
    const XMS::Assets::Model* described = XMS::Assets::FindModel(model_name);
    if (!described || described->animations.empty())
        return;
    const xr_string own_inside = xr_string(model_name) + ".ogf", own_file = xr_string(model_name) + ".omf";
    for (const XMS::Assets::Animation& row : described->animations)
    {
        const shared_str name = row.name.c_str();
        pcstr shared_from = nullptr;
        bool own = false;
        for (const MotionSlot& slot : m_rig->slots)
        {
            if (!slot.motions.motion_map()->contains(name))
                continue;
            pcstr id = slot.motions.id().c_str();
            if (xr_stricmp(id, own_inside.c_str()) && xr_stricmp(id, own_file.c_str()))
                shared_from = id;
            else
                own = true;
        }
        if (!own && shared_from)
            Msg("! %s: animation '%s' comes from %s, which other models share - it keeps its speed and flags",
                described->file.c_str(), row.name.c_str(), shared_from);
        else if (!own)
            Msg("! %s: the model has no animation '%s'", described->file.c_str(), row.name.c_str());
    }
}

void CKinematicsAnimated::Load(const char* N, IReader* data, u32 dwFlags, std::span<const shared_str> motions)
{
    inherited::Load(N, data, dwFlags);

    m_rig = xr_new<Rig>();
    if (bones->empty())
        return;
    for (const CBoneData* bone : *bones)
    {
        BoneKey& key = m_rig->bound.emplace_back();
        key.Q.set(bone->bind_transform);
        key.T = bone->bind_transform.c;
        m_rig->hinges.push_back(hinge_of(*bone));
    }
    Update_LastTime = 0;

    // False when there is no such file.
    const auto add_file = [&](pcstr file)
    {
        string_path path;
        if (!FS.exist(path, "$level$", file) && !FS.exist(path, "$game_meshes$", file))
            return false;
        if (shared_motions set = motion_sets::of_file(file, path, *bones))
            m_rig->add(N, std::move(set), *bones);
        else
            Msg("! error in model [%s]. Unable to load motion file '%s'.", N, file);
        return true;
    };
    bool found_all = true;
    const auto add_named = [&](pcstr file)
    {
        if (add_file(file))
            return;
        found_all = false;
        ModelRest::fail("Can't find motion file '%s'\nmodel '%s'", file, N);
    };

    // Load animation
    if (!motion_sets::each_named(*data, add_named))
    {
        string_path nm;
        strconcat(sizeof(nm), nm, N, ".ogf");
        if (shared_motions set = motion_sets::of_model(nm, *data, *bones))
            m_rig->add(N, std::move(set), *bones);
    }

    // A model does without one the game adds.
    for (const shared_str& file : motions)
    {
        if (!add_file(file.c_str()))
            Msg("! model [%s]: there is no file of motions '%s', which the game adds to it", N, file.c_str());
    }

    if (!found_all)
        return;
    if (m_rig->slots.empty())
    {
        ModelRest::fail("model '%s' is an animated one and has no motions the game can read", N);
        return;
    }

    m_rig->parts.load(this, N, m_rig->slots[0].motions.parts());
    for (u16 part = 0; part < MAX_PARTS; ++part)
    {
        for (const u32 bone : m_rig->parts.part(part).bones)
            m_rig->part_bones[part].set(bone);
    }

    check_described_motions(N);

    IBlend_Startup();
}

poses::PlayedMotion CKinematicsAnimated::Rig::played(const MotionID id, const float seconds) const
{
    const MotionSlot& slot = slots[id.slot];
    return {.clips = &slot.motions.clips(), .bones = slot.bones.data(), .clip = id.idx, .whole = slot.untold.empty(),
        .seconds = seconds};
}

poses::PlayedMotion CKinematicsAnimated::played(const BlendRef& motion, const float ahead) const
{
    CBlend then = *motion;
    if (ahead > 0.f)
        then.advance(ahead);
    else if (ahead < 0.f)
        then.go_back(-ahead);
    poses::PlayedMotion plays = m_rig->played(then.motionID, then.timeCurrent);
    plays.blend = motion;
    plays.channel = then.channel;
    plays.takes_over = then.channel == 0 && !then.effect;
    plays.weight = AnimationBlend::ApplyCurve(then.blendAmount, then.blendPower);
    if (then.in_place && !then.effect)
        plays.taken_out = way_over_ground(then.motionID, then.timeCurrent, then.bone_or_part);
    return plays;
}

poses::CarriedPose CKinematicsAnimated::carried(const u16 part, const float ahead) const
{
    const poses::GivingWay pose = m_giving_way[part].after(ahead);
    if (!pose)
        return {};
    return {m_carried.data(), pose.age(), pose.weight()};
}

gait::Book::Source CKinematicsAnimated::gait_source(const MotionID id) const
{
    BoneSet all;
    for (const BoneTree::Joint& joint : m_tree->from(m_tree->root()))
        all.set(joint.bone);
    CMotionDef* const def = m_rig->slots[id.slot].motions.motion_def(id.idx);
    return {.clip = {.frames = m_rig->slots[id.slot].motions.clips().frames(id.idx), .stops_at_end = def->StopAtEnd()},
        // What never changes once a model is loaded, and nothing of this one: it may be gone before the job is done.
        .pose = [rig = m_rig, tree = m_tree, all, id](const float seconds, const std::span<Fmatrix> places) {
            Fmatrix about_parents[BoneSet::capacity];
            rig->motion_alone(id, seconds, all, about_parents);
            for (const BoneTree::Joint& joint : tree->from(tree->root()))
            {
                if (joint.parent == BI_NONE)
                    places[joint.bone] = about_parents[joint.bone];
                else
                    places[joint.bone].mul_43(places[joint.parent], about_parents[joint.bone]);
            }
        }};
}

const gait::Gait* CKinematicsAnimated::gait_of(const MotionID id) const
{
    return m_rig->gaits.find(id.val(), [&] { return gait_source(id); });
}

void CKinematicsAnimated::LL_TellLegs(gait::Legs legs)
{
    if (m_rig && !LL_Legs())
        m_rig->gaits.legs(std::move(legs), LL_BoneCount());
}

const gait::Gait* CKinematicsAnimated::LL_Gait(const MotionID id)
{
    if (!LL_Legs() || !id.valid() || !motion_id_usable(id, "LL_Gait"))
        return nullptr;
    return gait_of(id);
}

poses::GroundWay CKinematicsAnimated::way_over_ground(const MotionID id, const float seconds, const u16 part) const
{
    const gait::Legs* const legs = LL_Legs();
    if (!legs || part >= MAX_PARTS || !m_rig->part_bones[part].test(legs->root))
        return {};
    const gait::Gait* const known = gait_of(id);
    if (!known || !known->known() || !known->travels)
        return {};
    // All that the motion moves hangs on the topmost bone of the part, and that one on nothing that moves.
    u16 top = legs->root;
    for (u16 bone = m_tree->parent(top); bone != BI_NONE && m_rig->part_bones[part].test(bone); bone = m_tree->parent(bone))
        top = bone;
    const gait::Way way = known->way_at(seconds);
    return {.bone = top, .place = way.place, .heading = way.heading};
}

void CKinematicsAnimated::motion_places(const BoneSet& moved, const BoneSources& sources, Fmatrix* places)
{
    for (const Area& area : m_areas)
    {
        BoneSet asked = area.bones & moved;
        if (asked.empty())
            continue;
        poses::PlayedMotion motions[MAX_BLENDED];
        u32 count = 0;
        for (const BlendRef& blend : area.motions)
        {
            if (sources.channels & 1 << blend->channel)
                motions[count++] = played(blend, sources.ahead);
        }
        poses::MotionMix mix{.motions = {motions, count}, .channel_shares = m_channel_shares, .bound = m_rig->bound.data(),
            .layers = sources.bare ? sources.over : m_layers.all()};
        for (u16 part = 0; part < MAX_PARTS && sources.channels & 1 << 0; ++part)
        {
            mix.carried = carried(part, sources.ahead);
            if (!mix.carried.joints)
                continue;
            if (const BoneSet of_part = asked & m_rig->part_bones[part]; !of_part.empty())
                poses::mix(mix, of_part, places);
            asked = asked - m_rig->part_bones[part];
        }
        mix.carried = {};
        if (!asked.empty())
            poses::mix(mix, asked, places);
    }
}

void CKinematicsAnimated::tell_motions(poses::PoseStamp& stamp) const
{
    for (const float share : m_channel_shares)
        stamp.add(share);
    for (u16 part = 0; part < MAX_PARTS; ++part)
    {
        if (const poses::GivingWay& pose = m_giving_way[part])
        {
            stamp.add(part);
            stamp.add(pose.age());
            stamp.add(pose.weight());
        }
    }
    for (const Area& area : m_areas)
    {
        stamp.add(area.bones);
        for (const BlendRef& motion : area.motions)
        {
            const poses::PlayedMotion plays = played(motion, 0.f);
            const ClipSet::Moment moment = plays.clips->at(plays.clip, plays.seconds);
            stamp.add(motion);
            stamp.add(plays.weight);
            stamp.add(plays.taken_out.bone);
            stamp.add(moment.frame);
            // A motion of one frame is the same at any moment.
            if (moment.next != moment.frame)
                stamp.add(moment.share);
        }
    }
}

void CKinematicsAnimated::Rig::motion_alone(
    const MotionID id, const float seconds, const BoneSet& bones, Fmatrix* places) const
{
    const poses::PlayedMotion alone = played(id, seconds);
    poses::mix({.motions = {&alone, 1}, .channel_shares = full_shares, .bound = bound.data()}, bones, places);
}

void CKinematicsAnimated::LL_MotionPose(const MotionID id, const float seconds, const std::span<Fmatrix> places,
    const u16 partition, const std::span<const poses::Layer> over)
{
    R_ASSERT(places.size() >= LL_BoneCount());
    std::ranges::fill(places, Fidentity);
    if (!motion_id_usable(id, "LL_MotionPose"))
        return;
    BoneSet moved;
    for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
        moved.set(bone);
    if (partition < MAX_PARTS)
        moved = moved & m_rig->part_bones[partition];
    Fmatrix about_parents[BoneSet::capacity];
    m_rig->motion_alone(id, seconds, moved, about_parents);
    for (const auto& [bone, parent] : m_tree->from(m_tree->root()))
    {
        const Fmatrix& stands_on = parent == BI_NONE ? Fidentity : places[parent];
        places[bone].mul_43(stands_on, moved.test(bone) ? about_parents[bone] : (*bones)[bone]->bind_transform);
        poses::apply(over, bone, stands_on, places[bone]);
    }
}

void CKinematicsAnimated::LL_MotionPlace(const MotionID id, const float seconds, const u16 bone, Fmatrix& place)
{
    place.identity();
    if (bone >= LL_BoneCount() || !motion_id_usable(id, "LL_MotionPlace"))
        return;
    BoneSet one;
    one.set(bone);
    Fmatrix places[BoneSet::capacity];
    m_rig->motion_alone(id, seconds, one, places);
    place = places[bone];
}

float CKinematicsAnimated::LL_NearestMoment(
    const MotionID id, const u16 partition, const BoneSet& counted, const float from, const float to, float* const cost)
{
    if (cost)
        *cost = flt_max;
    if (!motion_id_usable(id, "LL_NearestMoment"))
        return 0.f;
    CMotionDef* const def = m_rig->slots[id.slot].motions.motion_def(id.idx);
    const ClipSet& clips = m_rig->slots[id.slot].motions.clips();
    const bool stops = def->StopAtEnd();
    const float pace = def->Speed();

    // What is looked through: a loop goes round, of one that stops the last moments are left out.
    const float least_left = g_nearest_moment->least_left;
    const float length = float(std::max(clips.frames(id.idx), 1u) - 1) * SAMPLE_SPF;
    float first = from, latest = std::max(to, from);
    if (stops)
    {
        first = clampr(from, 0.f, length);
        latest = std::max(std::min(to, length - least_left * pace), first);
    }
    const bool whole = !stops && latest - first >= length;
    const u32 steps = whole ? std::max(u32(iFloor(length * SAMPLE_FPS + 0.5f)), 1u) - 1 :
                              u32(iFloor((latest - first) * SAMPLE_FPS + 0.01f));
    const auto within = [&](const float seconds) {
        if (stops)
            return std::min(seconds, length);
        return length > 0.f ? clampr(seconds - std::floor(seconds / length) * length, 0.f, length) : 0.f;
    };

    // The bones that count with those they hang on, every parent before its children.
    struct Link
    {
        u16 bone{}, parent{}; // the parent among these
        bool counts{};
    } links[BoneSet::capacity];
    u32 count = 0, root = 0;
    const gait::Legs* const legs = LL_Legs();
    const u16 root_bone = legs && legs->root < LL_BoneCount() ? legs->root : m_tree->root();
    BoneSet chain;
    const auto hangs_on = [&](u16 bone) {
        for (; bone != BI_NONE && !chain.test(bone); bone = m_tree->parent(bone))
            chain.set(bone);
    };
    hangs_on(root_bone);
    counted.for_each([&](const u16 bone) {
        if (bone < LL_BoneCount())
            hangs_on(bone);
    });
    u16 number[BoneSet::capacity];
    u32 many = 0;
    for (const auto& [bone, parent] : m_tree->from(m_tree->root()))
    {
        if (!chain.test(bone))
            continue;
        if (bone == root_bone)
            root = count;
        links[count] = {bone, parent == BI_NONE ? BI_NONE : number[parent], counted.test(bone)};
        if (links[count].counts)
            ++many;
        number[bone] = u16(count++);
    }
    if (!many)
        return within(first);

    Fmatrix places[BoneSet::capacity];
    const auto place = [&](const BoneKey* keys) {
        for (u32 i = 0; i < count; ++i)
        {
            const BoneKey& key = keys[links[i].bone];
            if (links[i].parent == BI_NONE)
                places[i].mk_xform(key.Q, key.T);
            else
                places[i].mul_43(places[links[i].parent], Fmatrix().mk_xform(key.Q, key.T));
        }
    };
    place(m_rig->bound.data());
    const Fmatrix from_bound = Fmatrix().invert(places[root]);
    // The counted ones over the ground under the root, seen along the way it looks.
    const auto stand = [&](const BoneKey* keys, Fvector* stands) {
        place(keys);
        const Fmatrix turned = Fmatrix().mul_43(places[root], from_bound);
        float sine = turned.k.x - turned.i.z, cosine = turned.i.x + turned.k.z;
        const float size = std::sqrt(sine * sine + cosine * cosine);
        sine = size > EPS_L ? sine / size : 0.f;
        cosine = size > EPS_L ? cosine / size : 1.f;
        for (u32 i = 0; i < count; ++i)
        {
            if (!links[i].counts)
                continue;
            const float x = places[i].c.x - places[root].c.x, z = places[i].c.z - places[root].c.z;
            (stands++)->set(x * cosine - z * sine, places[i].c.y, x * sine + z * cosine);
        }
    };

    BoneKey now[BoneSet::capacity], keys[ClipSet::key_count];
    Fvector shown[BoneSet::capacity], shown_speeds[BoneSet::capacity];
    {
        BoneKey was[BoneSet::capacity], will[BoneSet::capacity];
        chain.for_each([&](const u16 bone) { now[bone] = was[bone] = will[bone] = m_rig->bound[bone]; });
        // Of the same motion at the same moment the two speeds are told by the same two keys.
        const float span = clampr(pace > EPS_L ? SAMPLE_SPF / pace : 0.f, g_nearest_moment->nearest_poses,
            g_nearest_moment->farthest_poses);
        {
            ScopeLock lock(&m_pose_lock);
            for (u16 part = 0; part < MAX_PARTS; ++part)
            {
                const BoneSet inside = chain & m_rig->part_bones[part];
                if (inside.empty())
                    continue;
                const Going moments = going(part, span);
                show(part, inside, 0.f, now);
                show(part, inside, moments.before, was);
                show(part, inside, moments.after, will);
            }
        }
        Fvector before[BoneSet::capacity], after[BoneSet::capacity];
        stand(now, shown);
        stand(was, before);
        stand(will, after);
        for (u32 i = 0; i < many; ++i)
            shown_speeds[i].sub(after[i], before[i]).div(span);
    }

    // The other parts stay in what they are shown in.
    const BoneSet plays = partition < MAX_PARTS ? chain & m_rig->part_bones[partition] : chain;
    const BoneSet stays = chain - plays;
    u8 wanted[ClipSet::key_count]{};
    plays.for_each([&](const u16 bone) {
        wanted[bone] = 1;
        keys[bone] = m_rig->bound[bone];
    });
    const auto look = [&](const u32 step, Fvector* stands) {
        clips.sample(id.idx, clips.at(id.idx, within(first + float(step) * SAMPLE_SPF)),
            m_rig->slots[id.slot].bones.data(), wanted, keys);
        stays.for_each([&](const u16 bone) { keys[bone] = now[bone]; });
        stand(keys, stands);
    };

    const float speeds_count = _sqr(g_nearest_moment->speeds_count);
    const float rate = SAMPLE_FPS * pace;
    struct
    {
        float cost{flt_max}, before{flt_max}, after{flt_max};
        u32 step{};
    } best;
    Fvector rows[2][BoneSet::capacity];
    look(0, rows[0]);
    float previous = flt_max, first_cost = flt_max;
    for (u32 step = 0; step <= steps; ++step)
    {
        const Fvector* const here = rows[step % 2];
        Fvector* const next = rows[(step + 1) % 2];
        look(step + 1, next);
        float sum = 0.f;
        for (u32 i = 0; i < many; ++i)
        {
            const Fvector speed = Fvector().sub(next[i], here[i]).mul(rate);
            sum += here[i].distance_to_sqr(shown[i]) + speeds_count * speed.distance_to_sqr(shown_speeds[i]);
        }
        sum /= float(many);
        if (step && step == best.step + 1)
            best.after = sum;
        if (sum < best.cost)
            best = {sum, previous, flt_max, step};
        if (!step)
            first_cost = sum;
        previous = sum;
    }
    if (whole && steps > 1)
    {
        if (best.step == 0)
            best.before = previous;
        if (best.step == steps)
            best.after = first_cost;
    }

    // Between the keys the cost goes as a parabola does.
    float seconds = first + float(best.step) * SAMPLE_SPF;
    if (best.before < flt_max && best.after < flt_max)
    {
        const float falls = best.before - best.after, bend = best.before - 2.f * best.cost + best.after;
        if (bend > 0.f)
        {
            const float share = clampr(0.5f * falls / bend, -0.5f, 0.5f);
            seconds += share * SAMPLE_SPF;
            best.cost = std::max(best.cost - 0.25f * falls * share, 0.f);
        }
    }
    if (cost)
        *cost = best.cost;
    return within(stops ? std::min(seconds, latest) : seconds);
}

void CKinematicsAnimated::OnCalculateBones() { UpdateTracks(); }
void CKinematicsAnimated::SetBlendDestroyCallback(IBlendDestroyCallback* cb) { m_blend_destroy_callback = cb; }
} // namespace xray::render
