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

extern xr_vector<shared_str> g_player_hud_extra_omf;
extern xr_vector<std::pair<shared_str, shared_str>> g_player_hud_extra_omf_variants;
extern xr_vector<std::pair<shared_str, shared_str>> g_player_hud_extra_omf_by_model;

namespace xray::render
{
// Motion control
void CKinematicsAnimated::begin_on(const BoneSet& bones, CBlend* motion)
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
                [](const CBlend* a, const CBlend* b) { return a->blendAmount < b->blendAmount; }));
        }
        motions.push_back(motion);
    }
    join_areas();
}

void CKinematicsAnimated::end_everywhere(CBlend* motion)
{
    for (Area& area : m_areas)
    {
        if (CBlend** const at = std::find(area.motions.begin(), area.motions.end(), motion); at != area.motions.end())
            area.motions.erase(at);
    }
    join_areas();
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
    static const xr_token token_blend[] = {{"eFREE_SLOT", CBlend::eFREE_SLOT}, {"eAccrue", CBlend::eAccrue},
        {"eFalloff", CBlend::eFalloff}};
    return get_token_name(token_blend, blend);
}

static void dump_blend(CKinematicsAnimated* K, CBlend& B, u32 index)
{
    VERIFY(K);
    Msg("----------------------------------------------------------");
    Msg("blend index: %d, poiter: %p ", index, &B);
    Msg("time total: %f, speed: %f , power: %f ", B.timeTotal, B.speed, B.blendPower);
    Msg("ammount: %f, time current: %f, frame %d ", B.blendAmount, B.timeCurrent, B.dwFrame);
    Msg("accrue: %f, fallof: %f ", B.blendAccrue, B.blendFalloff);

    Msg("bonepart: %d, channel: %d, stop_at_end: %s, fall_at_end: %s ", B.bone_or_part, B.channel,
        name_bool(B.stop_at_end), name_bool(B.fall_at_end));
    Msg("state: %s, playing: %s, stop_at_end_callback: %s ", name_blend_type(B.blend_state()), name_bool(B.playing),
        name_bool(B.stop_at_end_callback));
    Msg("callback: %p callback param: %p", B.Callback, B.CallbackParam);

    if (B.blend_state() != CBlend::eFREE_SLOT)
    {
        Msg("motion : name %s, set: %s ", K->LL_MotionDefName_dbg(B.motionID).first,
            K->LL_MotionDefName_dbg(B.motionID).second);
    }
    Msg("----------------------------------------------------------");
}

void CKinematicsAnimated::LL_DumpBlends_dbg()
{
    Msg("==================dump blends=================================================");
    for (auto &it : blend_pool)
        dump_blend(this, it, u32(&it - blend_pool.begin()));
}

#endif

u32 CKinematicsAnimated::LL_PartBlendsCount(u32 bone_part_id) { return blend_cycle(bone_part_id).size(); }
CBlend* CKinematicsAnimated::LL_PartBlend(u32 bone_part_id, u32 n)
{
    if (LL_PartBlendsCount(bone_part_id) <= n)
        return nullptr;
    return blend_cycle(bone_part_id)[n];
}
void CKinematicsAnimated::LL_IterateBlends(IterateBlendsCallback& callback)
{
    for (auto &it : blend_pool)
        if (it.blend_state() != CBlend::eFREE_SLOT)
            callback(it);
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
void CKinematicsAnimated::LL_FadeCycle(u16 part, float falloff, u8 mask_channel /*= (1<<0)*/)
{
    // The game starts motions on its workers while the picture poses the same skeleton.
    ScopeLock lock(&m_pose_lock);
    BlendSVec& Blend = blend_cycles[part];

    for (u32 I = 0; I < Blend.size(); I++)
    {
        CBlend& B = *Blend[I];
        if (!(mask_channel & (1 << B.channel)))
            continue;
        B.set_falloff_state();
        B.blendFalloff = falloff;
        B.end_untold = false;
        if (B.stop_at_end)
            B.stop_at_end_callback = false; // callback не должен приходить!
    }
}
void CKinematicsAnimated::LL_CloseCycle(u16 part, u8 mask_channel /*= (1<<0)*/)
{
    if (BI_NONE == part)
        return;
    if (part >= MAX_PARTS)
        return;

    ScopeLock lock(&m_pose_lock);
    // destroy cycle(s)
    BlendSVecIt I = blend_cycles[part].begin(), E = blend_cycles[part].end();
    for (; I != E; I++)
    {
        CBlend& B = *(*I);
        if (!(mask_channel & (1 << B.channel)))
            continue;
        DestroyCycle(B);
        blend_cycles[part].erase(I); // ?
        E = blend_cycles[part].end();
        I--;
    }
    // blend_cycles[part].clear	(); // ?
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
    VERIFY(B.channel < MAX_CHANNELS);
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
    B.end_untold = false;
    B.Callback = Callback;
    B.CallbackParam = CallbackParam;

    B.channel = channel;
    B.fall_at_end = B.stop_at_end && (channel > 1);
}
void CKinematicsAnimated::IFXBlendSetup(
    CBlend& B, MotionID motion_ID, float blendAccrue, float blendFalloff, float Power, float Speed, u16 bone)
{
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
    B.stop_at_end_callback = true;
    B.end_untold = false;
    B.stop_at_end = false;
    //
    B.Callback = nullptr;
    B.CallbackParam = nullptr;

    B.channel = 0;
    B.fall_at_end = false;
}
CBlend* CKinematicsAnimated::LL_PlayCycle(u16 part, MotionID motion_ID, BOOL bMixing, float blendAccrue,
    float blendFalloff, float Speed, BOOL noloop, PlayCallback Callback, LPVOID CallbackParam, u8 channel /*=0*/)
{
    // validate and unroll
    if (!motion_ID.valid())
        return nullptr;
    if (BI_NONE == part)
    {
        for (u16 i = 0; i < MAX_PARTS; i++)
            LL_PlayCycle(
                i, motion_ID, bMixing, blendAccrue, blendFalloff, Speed, noloop, Callback, CallbackParam, channel);
        return nullptr;
    }
    if (part >= MAX_PARTS)
        return nullptr;
    if (!m_rig->parts.part(part).Name)
        return nullptr;
    if (!motion_id_usable(motion_ID, "LL_PlayCycle"))
        return nullptr;

    float effective_minimum_time = m_blend_min_time ? AnimationBlend::g_min_time : 0.f;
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
    // Process old cycles and create _new_
    if (channel == 0)
    {
        _DBG_SINGLE_USE_MARKER;
        if (bMixing)
            LL_FadeCycle(part, blendFalloff, 1 << channel);
        else
            LL_CloseCycle(part, 1 << channel);
    }
    CBlend* B = IBlend_Create();

    _DBG_SINGLE_USE_MARKER;
    IBlendSetup(
        *B, part, channel, motion_ID, bMixing, blendAccrue, blendFalloff, Speed, noloop, Callback, CallbackParam);
    begin_on(m_rig->part_bones[part], B);
    blend_cycles[part].push_back(B);
    return B;
}
CBlend* CKinematicsAnimated::LL_PlayCycle(
    u16 part, MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam, u8 channel /*=0*/)
{
    if (!motion_id_usable(motion_ID, "LL_PlayCycle"))
        return nullptr;
    CMotionDef* m_def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    VERIFY(m_def);
    return LL_PlayCycle(part, motion_ID, bMixIn, m_def->Accrue(), m_def->Falloff(), m_def->Speed(), m_def->StopAtEnd(),
        Callback, CallbackParam, channel);
}
CBlend* CKinematicsAnimated::PlayCycle(
    LPCSTR N, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam, u8 channel /*= 0*/)
{
    MotionID motion_ID = ID_Cycle(N);
    R_ASSERT3_CURE(motion_ID.valid(), "! MODEL: can't find cycle:", N, { return nullptr; });
    return PlayCycle(motion_ID, bMixIn, Callback, CallbackParam, channel);
}
CBlend* CKinematicsAnimated::PlayCycle(
    MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam, u8 channel /*= 0*/)
{
    if (!motion_id_usable(motion_ID, "PlayCycle"))
        return nullptr;
    CMotionDef* m_def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    VERIFY(m_def);
    return LL_PlayCycle(m_def->bone_or_part, motion_ID, bMixIn, m_def->Accrue(), m_def->Falloff(), m_def->Speed(),
        m_def->StopAtEnd(), Callback, CallbackParam, channel);
}

CBlend* CKinematicsAnimated::PlayCycle(
    u16 partition, MotionID motion_ID, BOOL bMixIn, PlayCallback Callback, LPVOID CallbackParam, u8 channel /*= 0*/)
{
    if (!motion_id_usable(motion_ID, "PlayCycle(partition)"))
        return nullptr;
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
CBlend* CKinematicsAnimated::PlayFX(MotionID motion_ID, float power_scale)
{
    if (!motion_id_usable(motion_ID, "PlayFX"))
        return nullptr;
    CMotionDef* m_def = m_rig->slots[motion_ID.slot].motions.motion_def(motion_ID.idx);
    VERIFY(m_def);
    return LL_PlayFX(m_def->bone_or_part, motion_ID, m_def->Accrue(), m_def->Falloff(), m_def->Speed(),
        m_def->Power() * power_scale);
}
CBlend* CKinematicsAnimated::PlayFX(LPCSTR N, float power_scale)
{
    MotionID motion_ID = ID_FX(N);
    return PlayFX(motion_ID, power_scale);
}

CBlend* CKinematicsAnimated::PlayFX_Safe(cpcstr N, float power_scale)
{
    MotionID motion_ID = ID_FX_Safe(N);
    if (motion_ID.valid())
        return PlayFX(motion_ID, power_scale);
    return nullptr;
}

// u16 part,u8 channel, MotionID motion_ID, BOOL  bMixing, float blendAccrue, float blendFalloff, float Speed, BOOL
// noloop, PlayCallback callback(), LPVOID CallbackParam)

CBlend* CKinematicsAnimated::LL_PlayFX(
    u16 bone, MotionID motion_ID, float blendAccrue, float blendFalloff, float Speed, float Power)
{
    if (!motion_id_usable(motion_ID, "LL_PlayFX"))
        return nullptr;
    if (BI_NONE == bone)
        bone = iRoot;
    if (bone >= LL_BoneCount())
    {
        Msg("! MODEL: the effect [slot %u, idx %u] is for the bone %u, the model has %u", u32(motion_ID.slot),
            u32(motion_ID.idx), u32(bone), u32(LL_BoneCount()));
        return nullptr;
    }
    ScopeLock lock(&m_pose_lock);
    if (blend_fx.size() >= MAX_BLENDED)
        return nullptr;

    CBlend* B = IBlend_Create();
    _DBG_SINGLE_USE_MARKER;
    IFXBlendSetup(*B, motion_ID, blendAccrue, blendFalloff, Power, Speed, bone);
    BoneSet moved;
    for (const BoneTree::Joint& joint : m_tree->from(bone))
        moved.set(joint.bone);
    begin_on(moved, B);

    blend_fx.push_back(B);
    return B;
}

void CKinematicsAnimated::DestroyCycle(CBlend& B)
{
    if (GetBlendDestroyCallback())
        GetBlendDestroyCallback()->BlendDestroy(B);
    m_layers.forget(B);
    B.set_free_state();
    end_everywhere(&B);
}

// returns true if play time out

void CKinematicsAnimated::LL_UpdateTracks(float dt, bool b_force, bool leave_blends)
{
    ScopeLock lock(&m_pose_lock);
    // The end of a motion is the game's to hear on its own thread: while poses are read it waits for the end of that.
    const bool reading = poses::phase().reading() != 0;
    bool untold = false;
    BlendSVecIt I, E;
    // Cycles
    for (u16 part = 0; part < MAX_PARTS; part++)
    {
        if (!m_rig->parts.part(part).Name)
            continue;
        I = blend_cycles[part].begin();
        E = blend_cycles[part].end();
        for (; I != E; I++)
        {
            CBlend& B = *(*I);
            if (!b_force && B.dwFrame == Device.dwFrame)
                continue;
            B.dwFrame = Device.dwFrame;
            const PlayCallback told = reading && B.Callback ? [](CBlend* ended) { ended->end_untold = true; } : B.Callback;
            const bool faded = B.update(dt, told);
            untold |= B.end_untold;
            if (faded && !leave_blends)
            {
                DestroyCycle(B);
                blend_cycles[part].erase(I);
                E = blend_cycles[part].end();
                I--;
            }
        }
    }

    if (untold)
        poses::phase().settle_later(*this);

    LL_UpdateFxTracks(dt);
}
void CKinematicsAnimated::pose_settle()
{
    inherited::pose_settle();
    // By number: the game may start and stop motions as it hears of an end.
    for (u32 i = 0; i < blend_pool.size(); ++i)
    {
        CBlend& B = blend_pool[i];
        if (B.end_untold && B.blend_state() != CBlend::eFREE_SLOT)
        {
            B.end_untold = false;
            B.Callback(&B);
        }
    }
}
void CKinematicsAnimated::LL_UpdateFxTracks(float dt)
{
    // FX
    BlendSVecIt I, E;
    I = blend_fx.begin();
    E = blend_fx.end();
    for (; I != E; I++)
    {
        CBlend& B = *(*I);
        if (!B.stop_at_end_callback)
        {
            B.playing = false;
            continue;
        }
        // B.timeCurrent += dt*B.speed;
        B.update_time(dt);
        switch (B.blend_state())
        {
        case CBlend::eFREE_SLOT: NODEFAULT;

        case CBlend::eAccrue:
            B.blendAmount += dt * B.blendAccrue * B.blendPower * B.speed;
            if (B.blendAmount >= B.blendPower)
            {
                // switch to fixed
                B.blendAmount = B.blendPower;
                B.set_falloff_state();
            }
            break;
        case CBlend::eFalloff:
            B.blendAmount -= dt * B.blendFalloff * B.blendPower * B.speed;
            if (B.blendAmount <= 0)
            {
                // destroy fx
                // B.blend = CBlend::eFREE_SLOT;
                m_layers.forget(B);
                B.set_free_state();
                end_everywhere(*I);
                blend_fx.erase(I);
                E = blend_fx.end();
                I--;
            }
            break;
        default: NODEFAULT;
        }
    }
}
void CKinematicsAnimated::UpdateTracks()
{
    _DBG_SINGLE_USE_MARKER;
    ScopeLock lock(&m_pose_lock);
    if (Update_LastTime == Device.dwTimeGlobal)
        return;

    u32 DT = Device.dwTimeGlobal - Update_LastTime;
    if (DT > 66)
        DT = 66;
    float dt = float(DT) / 1000.f;

    if (GetUpdateTracksCalback())
    {
        if ((*GetUpdateTracksCalback())(float(Device.dwTimeGlobal - Update_LastTime) / 1000.f, *this))
            Update_LastTime = Device.dwTimeGlobal;
        return;
    }
    Update_LastTime = Device.dwTimeGlobal;
    LL_UpdateTracks(dt, false, false);
}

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
    m_update_tracks_callback = nullptr;
}
void CKinematicsAnimated::LL_SetChannelFactor(u16 channel, float factor)
{
    ScopeLock lock(&m_pose_lock);
    m_channel_shares[channel] = factor;
}
void CKinematicsAnimated::IBlend_Startup()
{
    _DBG_SINGLE_USE_MARKER;
    CBlend B;

    B.set_free_state();
    B.end_untold = false;

#ifdef DEBUG
    B.set_falloff_state();
#endif

    blend_pool.clear();
    for (u32 i = 0; i < MAX_BLENDED_POOL; i++)
    {
        blend_pool.push_back(B);
#ifdef DEBUG
        blend_pool.back().set_free_state();
#endif
    }
    // cycles+fx clear
    for (u32 i = 0; i < MAX_PARTS; i++)
        blend_cycles[i].clear();
    blend_fx.clear();
    BoneSet all;
    for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
        all.set(bone);
    m_areas.assign(1, Area{all, {}});
    std::ranges::fill(m_channel_shares, 1.f);
}

CBlend* CKinematicsAnimated::IBlend_Create()
{
    UpdateTracks();
    _DBG_SINGLE_USE_MARKER;
    for (auto &it : blend_pool)
        if (it.blend_state() == CBlend::eFREE_SLOT)
            return &it;
    FATAL("Too many blended motions requisted");
    return nullptr;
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

    // Init blend pool
    IBlend_Startup();
}

poses::PlayedMotion CKinematicsAnimated::played(const MotionID id, const float seconds) const
{
    const MotionSlot& slot = m_rig->slots[id.slot];
    return {.clips = &slot.motions.clips(), .bones = slot.bones.data(), .clip = id.idx, .whole = slot.whole, .seconds = seconds};
}

void CKinematicsAnimated::motion_places(const BoneSet& moved, const BoneSources& sources, Fmatrix* places)
{
    for (const Area& area : m_areas)
    {
        const BoneSet asked = area.bones & moved;
        if (asked.empty())
            continue;
        poses::PlayedMotion motions[MAX_BLENDED];
        u32 count = 0;
        for (const CBlend* const blend : area.motions)
        {
            if (!(sources.channels & 1 << blend->channel))
                continue;
            CBlend later;
            later.set(*blend);
            if (sources.ahead > 0.f)
                later.update(sources.ahead, nullptr);
            poses::PlayedMotion& motion = motions[count++] = played(blend->motionID, later.timeCurrent);
            motion.blend = blend;
            motion.channel = blend->channel;
            motion.weight = AnimationBlend::ApplyCurve(later.blendAmount, blend->blendPower);
        }
        poses::mix({.motions = {motions, count}, .channel_shares = m_channel_shares, .bound = m_rig->bound.data(),
            .layers = sources.bare ? sources.over : m_layers.all()}, asked, places);
    }
}

void CKinematicsAnimated::LL_MotionPose(MotionID id, const float seconds, xr_vector<Fmatrix>& places)
{
    places.assign(LL_BoneCount(), Fidentity);
    if (!motion_id_usable(id, "LL_MotionPose"))
        return;
    BoneSet all;
    for (u16 bone = 0; bone < LL_BoneCount(); ++bone)
        all.set(bone);
    const poses::PlayedMotion alone = played(id, seconds);
    Fmatrix about_parents[BoneSet::capacity];
    poses::mix({.motions = {&alone, 1}, .channel_shares = m_channel_shares, .bound = m_rig->bound.data()}, all, about_parents);
    for (const auto& [bone, parent] : m_tree->from(m_tree->root()))
        places[bone].mul_43(parent == BI_NONE ? Fidentity : places[parent], about_parents[bone]);
}

bool CKinematicsAnimated::LL_MotionPlace(const CBlend& motion, const u16 bone, Fmatrix& place)
{
    ScopeLock lock(&m_pose_lock);
    const auto area = std::ranges::find_if(m_areas, [bone](const Area& a) { return a.bones.test(bone); });
    if (area == m_areas.end() || std::ranges::find(area->motions, &motion) == area->motions.end())
        return false;
    BoneSet one;
    one.set(bone);
    const poses::PlayedMotion alone = played(motion.motionID, motion.timeCurrent);
    Fmatrix places[BoneSet::capacity];
    poses::mix({.motions = {&alone, 1}, .channel_shares = m_channel_shares, .bound = m_rig->bound.data()}, one, places);
    place = places[bone];
    return true;
}

void CKinematicsAnimated::OnCalculateBones() { UpdateTracks(); }
IBlendDestroyCallback* CKinematicsAnimated::GetBlendDestroyCallback() { return m_blend_destroy_callback; }
void CKinematicsAnimated::SetUpdateTracksCalback(IUpdateTracksCallback* callback)
{
    m_update_tracks_callback = callback;
}

void CKinematicsAnimated::SetBlendDestroyCallback(IBlendDestroyCallback* cb) { m_blend_destroy_callback = cb; }
} // namespace xray::render
