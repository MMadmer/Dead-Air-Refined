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
#include "xrCore/XMS/xms_assets.h"
#include "xrCore/xr_token.h"
#ifdef DEBUG
#include "xrCore/dump_string.h"
#endif

#include <algorithm>
#include <utility>

extern xr_vector<shared_str> g_player_hud_extra_omf;
extern xr_vector<std::pair<shared_str, shared_str>> g_player_hud_extra_omf_variants;
extern xr_vector<std::pair<shared_str, shared_str>> g_player_hud_extra_omf_by_model;

namespace xray::render
{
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

#if defined(DEBUG)

std::pair<LPCSTR, LPCSTR> CKinematicsAnimated::LL_MotionDefName_dbg(MotionID ID)
{
    shared_motions& s_mots = m_rig->slots[ID.slot].motions;
    for (auto &it : *s_mots.motion_map())
        if (it.second == ID.idx)
            return std::make_pair(it.first.c_str(), s_mots.id().c_str());
    return std::make_pair((LPCSTR)nullptr, (LPCSTR)nullptr);
}

static LPCSTR name_bool(BOOL v)
{
    static const xr_token token_bool[] = {{"false", 0}, {"true", 1}};
    return get_token_name(token_bool, v);
}

static LPCSTR name_blend_type(CBlend::ECurvature blend)
{
    return blend == CBlend::eAccrue ? "eAccrue" : "eFalloff";
}

static void dump_blend(CKinematicsAnimated* K, const CBlend& B, u32 index)
{
    VERIFY(K);
    Msg("----------------------------------------------------------");
    Msg("blend index: %d, poiter: %p ", index, &B);
    Msg("time total: %f, speed: %f , power: %f ", B.timeTotal, B.speed, B.blendPower);
    Msg("ammount: %f, time current: %f ", B.blendAmount, B.timeCurrent);
    Msg("accrue: %f, fallof: %f ", B.blendAccrue, B.blendFalloff);

    Msg("bonepart: %d, channel: %d, stop_at_end: %s, fall_at_end: %s ", B.bone_or_part, B.channel,
        name_bool(B.stop_at_end), name_bool(B.fall_at_end));
    Msg("state: %s, playing: %s, stop_at_end_callback: %s ", name_blend_type(B.blend_state()), name_bool(B.playing),
        name_bool(B.stop_at_end_callback));
    Msg("callback: %p callback param: %p", B.Callback, B.CallbackParam);

    Msg("motion : name %s, set: %s ", K->LL_MotionDefName_dbg(B.motionID).first,
        K->LL_MotionDefName_dbg(B.motionID).second);
    Msg("----------------------------------------------------------");
}

void CKinematicsAnimated::LL_DumpBlends_dbg()
{
    Msg("==================dump blends=================================================");
    ScopeLock lock(&m_pose_lock);
    u32 index = 0;
    for (const xr_vector<BlendRef>& cycles : m_cycles)
        for (const BlendRef& motion : cycles)
            dump_blend(this, *motion, index++);
    for (const BlendRef& motion : m_effects)
        dump_blend(this, *motion, index++);
}

#endif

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

// The part is carried on from what its cycles show, and the one that comes finds that pose in its way instead of them.
// The effects go on over either.
void CKinematicsAnimated::carry(const u16 part, const float falloff)
{
    const auto shown = std::ranges::find_if(m_cycles[part], [](const BlendRef& cycle) {
        return cycle->channel == 0 && cycle->blend_state() == CBlend::eAccrue;
    });
    const bool plays = shown != m_cycles[part].end();
    const poses::GivingWay before = m_giving_way[part];
    // Nobody saw a cycle yet that began at this very moment.
    const bool seen = plays && (*shown)->blendAmount > EPS_S;
    if (seen || before)
    {
        const BoneSet& bones = m_rig->part_bones[part];
        const auto pose = [&](const float ahead, BoneKey* keys) {
            const poses::PlayedMotion motion = plays ? played(*shown, ahead) : poses::PlayedMotion{};
            poses::mix_first({.motions = {&motion, size_t(plays)}, .channel_shares = m_channel_shares,
                .bound = m_rig->bound.data(), .layers = m_layers.all(), .carried = carried(part, ahead)}, bones, keys);
        };
        constexpr float soon = 1.f / 60.f;
        BoneKey now[BoneSet::capacity], then[BoneSet::capacity];
        pose(0.f, now);
        pose(soon, then);
        m_carried.resize(LL_BoneCount());
        m_rests.resize(LL_BoneCount());
        bones.for_each([&](const u16 bone) { m_carried[bone] = now[bone]; });
        poses::come_to_rest(bones, now, then, soon, m_rests.data());

        // Interrupted half way in, a cycle gives way in half the time. One that is alone on the part is all of the pose.
        const float weight = seen ? AnimationBlend::ApplyCurve((*shown)->blendAmount, (*shown)->blendPower) : 0.f;
        const float whole = weight + before.weight();
        m_giving_way[part] = {std::max(before.amount(), fis_zero(whole) ? 1.f : weight / whole), falloff};
    }
    if (plays)
        leave(*shown);
}

// What gives way to another motion comes to no end of its own.
void CKinematicsAnimated::fade(const u16 part, const float falloff)
{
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

void CKinematicsAnimated::IBlendSetup(CBlend& B, u16 part, u8 channel, MotionID motion_ID, BOOL bMixing,
    float blendAccrue, float /*blendFalloff*/, float Speed, BOOL noloop, PlayCallback Callback, LPVOID CallbackParam)
{
    VERIFY(channel < MAX_CHANNELS);
    // Setup blend params
    if (bMixing)
    {
        B.set_accrue_state();
        B.blendAmount = EPS_S;
    }
    else
    {
        B.set_accrue_state();
        B.blendAmount = 1;
    }
    B.blendPower = 1;
    B.speed = Speed;
    B.motionID = motion_ID;
    B.timeCurrent = 0;
    B.timeTotal = float(LL_MotionFrames(motion_ID)) * SAMPLE_SPF;
    B.blendAccrue = blendAccrue;
    // Previous cycles consume falloff; the new cycle only accrues.
    B.blendFalloff = 0;
    B.bone_or_part = part;
    B.stop_at_end = noloop;
    B.playing = true;
    B.stop_at_end_callback = true;
    B.Callback = Callback;
    B.CallbackParam = CallbackParam;

    B.channel = channel;
    B.fall_at_end = B.stop_at_end && (channel > 1);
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
BlendRef CKinematicsAnimated::LL_PlayCycle(u16 part, MotionID motion_ID, BOOL bMixing, float blendAccrue,
    float blendFalloff, float Speed, BOOL noloop, PlayCallback Callback, LPVOID CallbackParam, u8 channel /*=0*/)
{
    // validate and unroll
    if (!motion_ID.valid())
        return {};
    if (BI_NONE == part)
    {
        for (u16 i = 0; i < MAX_PARTS; i++)
            LL_PlayCycle(
                i, motion_ID, bMixing, blendAccrue, blendFalloff, Speed, noloop, Callback, CallbackParam, channel);
        return {};
    }
    if (part >= MAX_PARTS)
        return {};
    if (!m_rig->parts.part(part).Name)
        return {};
    if (!motion_id_usable(motion_ID, "LL_PlayCycle"))
        return {};

    float effective_minimum_time = m_authored_blends ? 0.f : AnimationBlend::g_min_time;
    const float absolute_speed = _abs(Speed);
    if (effective_minimum_time > 0.f && noloop && absolute_speed > EPS_S)
    {
        const float time_total = float(LL_MotionFrames(motion_ID)) * SAMPLE_SPF;
        const float playable_time = _max(time_total - (SAMPLE_SPF + EPS), 0.f) / absolute_speed;
        if (playable_time > EPS_S)
            effective_minimum_time = _min(effective_minimum_time, playable_time);
    }

    // A cut also drops the cycles it replaces at once, whatever falloff the file gives.
    const bool cut = blendAccrue <= 0.f && effective_minimum_time <= 0.f;
    blendAccrue = AnimationBlend::ApplyMinimumTime(blendAccrue, effective_minimum_time);
    blendFalloff = cut ? AnimationBlend::CutRate : AnimationBlend::ApplyMinimumTime(blendFalloff, effective_minimum_time);

    ScopeLock lock(&m_pose_lock);
    // Nothing on the part hides the first moment of it.
    if (!bMixing || std::ranges::none_of(m_cycles[part], [channel](const BlendRef& other) { return other->channel == channel; }))
        CalculateBones_Invalidate();
    // Process old cycles and create _new_
    if (channel == 0)
    {
        if (!bMixing)
            close(part, 1 << 0);
        else
        {
            if (!m_authored_blends)
                carry(part, blendFalloff);
            fade(part, blendFalloff);
        }
    }
    catch_up();
    const BlendRef motion = BlendRef::take();

    IBlendSetup(
        *motion, part, channel, motion_ID, bMixing, blendAccrue, blendFalloff, Speed, noloop, Callback, CallbackParam);
    begin_on(m_rig->part_bones[part], motion);
    m_cycles[part].push_back(motion);
    tell();
    return motion;
}
BlendRef CKinematicsAnimated::LL_PlayCycle(
    u16 part, MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam, u8 channel /*=0*/)
{
    if (!motion_id_usable(motion_ID, "LL_PlayCycle"))
        return {};
    CMotionDef* m_def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    VERIFY(m_def);
    return LL_PlayCycle(part, motion_ID, bMixIn, m_def->Accrue(), m_def->Falloff(), m_def->Speed(), m_def->StopAtEnd(),
        Callback, CallbackParam, channel);
}
BlendRef CKinematicsAnimated::PlayCycle(
    LPCSTR N, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam, u8 channel /*= 0*/)
{
    MotionID motion_ID = ID_Cycle(N);
    R_ASSERT3_CURE(motion_ID.valid(), "! MODEL: can't find cycle:", N, { return {}; });
    return PlayCycle(motion_ID, bMixIn, Callback, CallbackParam, channel);
}
BlendRef CKinematicsAnimated::PlayCycle(
    MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam, u8 channel /*= 0*/)
{
    if (!motion_id_usable(motion_ID, "PlayCycle"))
        return {};
    CMotionDef* m_def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    VERIFY(m_def);
    return LL_PlayCycle(m_def->bone_or_part, motion_ID, bMixIn, m_def->Accrue(), m_def->Falloff(), m_def->Speed(),
        m_def->StopAtEnd(), Callback, CallbackParam, channel);
}

BlendRef CKinematicsAnimated::PlayCycle(
    u16 partition, MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam, u8 channel /*= 0*/)
{
    if (!motion_id_usable(motion_ID, "PlayCycle(partition)"))
        return {};
    CMotionDef* m_def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    VERIFY(m_def);
    return LL_PlayCycle(partition, motion_ID, bMixIn, m_def->Accrue(), m_def->Falloff(), m_def->Speed(),
        m_def->StopAtEnd(), Callback, CallbackParam, channel);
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

BlendRef CKinematicsAnimated::PlayFX_Safe(cpcstr N, float power_scale)
{
    MotionID motion_ID = ID_FX_Safe(N);
    if (motion_ID.valid())
        return PlayFX(motion_ID, power_scale);
    return {};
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
        advance(float(std::min(Device.dwTimeGlobal - Update_LastTime, 66u)) / 1000.f);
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
void CKinematicsAnimated::Copy(dxRender_Visual* P)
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

void CKinematicsAnimated::Rig::add(shared_motions&& motions, const vecBones& bones)
{
    MotionSlot& slot = slots.emplace_back();
    slot.motions = std::move(motions);
    BoneSet known;
    for (const shared_str& track : slot.motions.tracks())
    {
        const auto bone = std::ranges::find(bones, track, &CBoneData::name);
        slot.bones.push_back(bone == bones.end() ? ClipSet::nobody : (*bone)->GetSelfID());
        if (bone != bones.end())
            known.set((*bone)->GetSelfID());
    }
    slot.whole = known.count() == bones.size();
    if (known.empty())
        Msg("! %s: the motions of this file are of another skeleton, the model stands still in them", slot.motions.id().c_str());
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

void CKinematicsAnimated::Load(const char* N, IReader* data, u32 dwFlags)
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
    }
    Update_LastTime = 0;

    bool found_all = true;
    const auto loadOMF = [&](LPCSTR _path)
    {
        string_path fn;
        if (!FS.exist(fn, "$level$", _path) && !FS.exist(fn, "$game_meshes$", _path))
        {
            found_all = false;
            ModelRest::fail("Can't find motion file '%s'\nmodel '%s'", _path, N);
        }
        else if (shared_motions set = motion_sets::of_file(_path, fn, *bones))
            m_rig->add(std::move(set), *bones);
        else
            Msg("! error in model [%s]. Unable to load motion file '%s'.", N, _path);
    };
    // A file, or all the files of a folder.
    const auto load_named = [&](string_path& name)
    {
        if (!strstr(name, "\\*.omf"))
        {
            xr_strcat(name, ".omf");
            loadOMF(name);
            return;
        }
        FS_FileSet files;
        FS.file_list(files, "$game_meshes$", FS_ListFiles, name);
        FS.file_list(files, "$level$", FS_ListFiles, name);
        for (const FS_File& file : files)
            loadOMF(file.name.c_str());
    };

    // Load animation
    string_path named;
    if (data->find_chunk(OGF_S_MOTION_REFS))
    {
        string_path items;
        data->r_stringZ(items, sizeof(items));
        const int count = _GetItemCount(items);
        for (int i = 0; i < count; ++i)
        {
            _GetItem(items, i, named);
            load_named(named);
        }
    }
    else if (data->find_chunk(OGF_S_MOTION_REFS2))
    {
        const u32 count = data->r_u32();
        for (u32 i = 0; i < count && data->elapsed() > 0; ++i)
        {
            data->r_stringZ(named, sizeof(named));
            load_named(named);
        }
    }
    else
    {
        string_path nm;
        strconcat(sizeof(nm), nm, N, ".ogf");
        if (shared_motions set = motion_sets::of_model(nm, *data, *bones))
            m_rig->add(std::move(set), *bones);
    }

    // The player HANDS model takes EXTRA motion files on top of its authored refs (the 3D PDA
    // hand set lives in its own .omf, and the hands models list their omfs explicitly); a missing
    // file only logs - loadOMF's own failure is reserved for refs authored into the model.
    if (dwFlags & VLOAD_HANDS)
    {
        // Rig-family variants first: a hands model whose path matches a variant substring
        // (the exo family has its own bind pose) loads the matching retargeted file(s)
        // INSTEAD of the base list.
        xr_vector<shared_str> matched;
        for (const auto& [match, path] : g_player_hud_extra_omf_variants)
            if (strstr(N, match.c_str()))
                matched.push_back(path);
        const auto& list = matched.empty() ? g_player_hud_extra_omf : matched;
        for (const auto& extra : list)
        {
            string_path fn;
            if (FS.exist(fn, "$game_meshes$", extra.c_str()) || FS.exist(fn, "$level$", extra.c_str()))
                loadOMF(extra.c_str());
            else
                Msg("! [pda3d] extra hud omf not found: %s", extra.c_str());
        }

        // Per-model sets (the animation module): matched on the model file stem, a glob takes
        // every file of the directory. Added on top of the lists above.
        if (!g_player_hud_extra_omf_by_model.empty())
        {
            pcstr stem = N;
            for (pcstr p = N; *p; ++p)
                if (*p == '\\' || *p == '/')
                    stem = p + 1;
            for (const auto& [model, path] : g_player_hud_extra_omf_by_model)
            {
                if (0 != xr_stricmp(stem, model.c_str()))
                    continue;
                if (strstr(path.c_str(), "*"))
                {
                    FS_FileSet fset;
                    FS.file_list(fset, "$game_meshes$", FS_ListFiles, path.c_str());
                    for (const auto& f : fset)
                        loadOMF(f.name.c_str());
                    if (fset.empty())
                        Msg("! [hud-anim] no omf matches %s for hands model %s", path.c_str(), stem);
                }
                else
                {
                    string_path fn;
                    if (FS.exist(fn, "$game_meshes$", path.c_str()) || FS.exist(fn, "$level$", path.c_str()))
                        loadOMF(path.c_str());
                    else
                        Msg("! [hud-anim] extra omf not found: %s (hands model %s)", path.c_str(), stem);
                }
            }
        }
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

poses::PlayedMotion CKinematicsAnimated::played(const MotionID id, const float seconds) const
{
    const MotionSlot& slot = m_rig->slots[id.slot];
    return {.clips = &slot.motions.clips(), .bones = slot.bones.data(), .clip = id.idx, .whole = slot.whole, .seconds = seconds};
}

poses::PlayedMotion CKinematicsAnimated::played(const BlendRef& motion, const float ahead) const
{
    CBlend then = *motion;
    if (ahead > 0.f)
        then.advance(ahead);
    poses::PlayedMotion plays = played(then.motionID, then.timeCurrent);
    plays.blend = motion;
    plays.channel = then.channel;
    plays.weight = AnimationBlend::ApplyCurve(then.blendAmount, then.blendPower);
    return plays;
}

poses::CarriedPose CKinematicsAnimated::carried(const u16 part, const float ahead) const
{
    const poses::GivingWay pose = m_giving_way[part].after(ahead);
    if (!pose)
        return {};
    return {m_carried.data(), m_rests.data(), pose.way(), pose.weight()};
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
            if (!mix.carried.from)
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
            stamp.add(pose.way());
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
            stamp.add(moment.frame);
            // A motion of one frame is the same at any moment.
            if (moment.next != moment.frame)
                stamp.add(moment.share);
        }
    }
}

void CKinematicsAnimated::motion_alone(
    const MotionID id, const float seconds, const BoneSet& bones, Fmatrix* places) const
{
    const poses::PlayedMotion alone = played(id, seconds);
    poses::mix({.motions = {&alone, 1}, .channel_shares = m_channel_shares, .bound = m_rig->bound.data()}, bones, places);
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
    motion_alone(id, seconds, moved, about_parents);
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
    motion_alone(id, seconds, one, places);
    place = places[bone];
}

void CKinematicsAnimated::OnCalculateBones() { UpdateTracks(); }
IBlendDestroyCallback* CKinematicsAnimated::GetBlendDestroyCallback() { return m_blend_destroy_callback; }
void CKinematicsAnimated::SetBlendDestroyCallback(IBlendDestroyCallback* cb) { m_blend_destroy_callback = cb; }
} // namespace xray::render
