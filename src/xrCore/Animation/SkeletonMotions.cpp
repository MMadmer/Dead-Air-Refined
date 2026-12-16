//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonMotions.hpp"
#include "LoopSeam.h"
#include "xrCore/XMS/xms_assets.h"

#include "AnimationBlendSettings.hpp"
#include "FMesh.hpp"
#include "Motion.hpp"
#include "Include/xrRender/Kinematics.h"

#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace AnimationBlend
{
float g_min_time = 0.2f;
u32 g_curve = Smooth;
float g_fall_at_end_time = 0.5f;
float g_default_motion_accrue_time = 0.5f;
float g_default_motion_falloff_time = 0.5f;
float g_movement_blend_fraction = 0.2f;

namespace
{
constexpr pcstr Section = "animation_blend";

float ReadFloat(
    const CInifile* settings, pcstr key, const float fallback, const bool allow_zero, const float maximum = flt_max)
{
    pcstr raw = READ_IF_EXISTS(settings, r_string, Section, key, nullptr);
    if (!raw)
        return fallback;

    errno = 0;
    char* end{};
    const float value = std::strtof(raw, &end);
    while (end && std::isspace(static_cast<unsigned char>(*end)))
        ++end;

    const bool valid = end && end != raw && !*end && errno != ERANGE && std::isfinite(value) &&
        (allow_zero ? value >= 0.f : value > 0.f) && value <= maximum;
    if (valid)
        return value;

    Msg("! [%s] invalid %s = '%s'; using %.6g", Section, key, raw, fallback);
    return fallback;
}
}

void LoadSettings(const CInifile* settings)
{
    if (!settings)
        return;

    g_curve = Smooth;
    g_min_time = ReadFloat(settings, "min_time", 0.2f, true);
    g_fall_at_end_time = ReadFloat(settings, "fall_at_end_time", 0.5f, false);
    g_default_motion_accrue_time = ReadFloat(settings, "default_motion_accrue_time", 0.5f, false);
    g_default_motion_falloff_time = ReadFloat(settings, "default_motion_falloff_time", 0.5f, false);
    g_movement_blend_fraction = ReadFloat(settings, "movement_blend_fraction", 0.2f, true, 1.f);

    pcstr curve = READ_IF_EXISTS(settings, r_string, Section, "curve", "smooth");
    if (xr_strcmpi(curve, "linear") == 0)
        g_curve = Linear;
    else if (xr_strcmpi(curve, "smooth") == 0)
        g_curve = Smooth;
    else
    {
        Msg("! [%s] invalid curve = '%s'; using smooth", Section, curve);
        g_curve = Smooth;
    }
}
}

motions_container* g_pMotionsContainer = nullptr;

u16 CPartition::part_id(const shared_str& name) const
{
    for (u16 i = 0; i < MAX_PARTS; ++i)
    {
        const CPartDef& pd = part(i);
        if (pd.Name == name)
            return i;
    }
    Msg("! there is no part named [%s]", name.c_str());
    return u16(-1);
}

void CPartition::load(IKinematics* V, pcstr model_name)
{
    string_path fn, fn_full;
    xr_strcpy(fn, sizeof(fn), model_name);
    if (strext(fn))
        *strext(fn) = 0;
    xr_strcat(fn, sizeof(fn), ".ltx");

    FS.update_path(fn_full, "$game_meshes$", fn);

    CInifile ini(fn_full, TRUE, TRUE, FALSE);

    if (ini.sections().size() == 0)
        return;
    const shared_str part_name = "partition_name";
    for (u32 i = 0; i < MAX_PARTS; ++i)
    {
        string64 buff;
        xr_sprintf(buff, sizeof(buff), "part_%d", i);

        CInifile::Sect S = ini.r_section(buff);
        auto it = S.Data.cbegin();
        auto it_e = S.Data.cend();
        if (S.Data.size())
        {
            P[i].bones.clear();
        }
        for (; it != it_e; ++it)
        {
            const CInifile::Item& I = *it;
            if (I.first == part_name)
            {
                P[i].Name = I.second;
            }
            else
            {
                u32 bid = V->LL_BoneID(I.first.c_str());
                P[i].bones.push_back(bid);
            }
        }
    }
}

u16 find_bone_id(vecBones* bones, shared_str nm)
{
    for (u16 i = 0; i < (u16)bones->size(); i++)
        if (bones->at(i)->name == nm)
            return i;
    return BI_NONE;
}

//-----------------------------------------------------------------------
BOOL motions_value::load(pcstr N, IReader* data, vecBones* bones)
{
    static const bool extraLog = strstr(Core.Params, "-extralog");
    if (extraLog)
        Msg("Loading motion %s", N);

    m_id = N;

    bool bRes = true;
    // Load definitions
    xr_vector<u16> rm_bones(bones->size(), BI_NONE);
    IReader* MP = data->open_chunk(OGF_S_SMPARAMS);

    if (MP)
    {
        const u16 vers = MP->r_u16();
        u16 part_bone_cnt = 0;
        string128 buf;
        R_ASSERT3(vers <= xrOGF_SMParamsVersion, "Invalid OGF/OMF version:", N);

        // partitions
        u16 part_count;
        part_count = MP->r_u16();

        for (u16 part_i = 0; part_i < part_count; part_i++)
        {
            CPartDef& PART = m_partition[part_i];
            MP->r_stringZ(buf, sizeof(buf));
            PART.Name = xr_strlwr(buf);
            PART.bones.resize(MP->r_u16());

            for (xr_vector<u32>::iterator b_it = PART.bones.begin(); b_it < PART.bones.end(); ++b_it)
            {
                MP->r_stringZ(buf, sizeof(buf));
                u16 m_idx = u16(MP->r_u32());
                *b_it = find_bone_id(bones, buf);
#ifdef _EDITOR
                if (*b_it == BI_NONE)
                {
                    bRes = false;
                    Msg("! Can't find bone: '%s'", buf);
                }

                if (rm_bones.size() <= m_idx)
                {
                    bRes = false;
                    Msg("! Can't load: '%s' invalid bones count", N);
                }
#else
                VERIFY3(*b_it != BI_NONE, "Can't find bone:", buf);
#endif
                // m_idx comes straight from the file; a corrupt OMF wrote past rm_bones in release.
                if (bRes && m_idx < rm_bones.size())
                    rm_bones[m_idx] = u16(*b_it);
            }
            part_bone_cnt = u16(part_bone_cnt + (u16)PART.bones.size());
        }

#ifdef _EDITOR
        if (part_bone_cnt != (u16)bones->size())
        {
            bRes = false;
            Msg("! Different bone count[%s] [Object: '%d' <-> Motions: '%d']", N, bones->size(), part_bone_cnt);
        }
#else
        VERIFY3(part_bone_cnt == (u16)bones->size(), "Different bone count '%s'", N);
#endif
        if (bRes)
        {
            // motion defs (cycle&fx)
            const u16 mot_count = MP->r_u16();
            m_mdefs.resize(mot_count);

            for (u16 mot_i = 0; mot_i < mot_count; mot_i++)
            {
                MP->r_stringZ(buf, sizeof(buf));
                shared_str nm = xr_strlwr(buf);
                const u32 dwFlags = MP->r_u32();
                CMotionDef& D = m_mdefs[mot_i];
                D.Load(MP, dwFlags, vers);
                //. m_mdefs.push_back (D);

                if (dwFlags & esmFX)
                    m_fx.insert(std::make_pair(nm, mot_i));
                else
                    m_cycle.insert(std::make_pair(nm, mot_i));

                m_motion_map.insert(std::make_pair(nm, mot_i));
            }
        }
        MP->close();
    }
    else
    {
        xrDebug::Fatal(DEBUG_INFO, "Old skinned model version unsupported! (%s)", N);
    }
    if (!bRes)
        return false;

    // Load animation
    IReader* MS = data->open_chunk(OGF_S_MOTIONS);
    if (!MS)
        return false;

    u32 dwCNT = 0;
    MS->r_chunk_safe(0, &dwCNT, sizeof(dwCNT));
    VERIFY(dwCNT < 0x3FFF); // MotionID 2 bit - slot, 14 bit - motion index

    // set per bone motion size
    for (u32 i = 0; i < bones->size(); i++)
        m_motions[bones->at(i)->name].resize(dwCNT);

    static const bool loop_log = strstr(Core.Params, "-anim_loop_log");
    // The flags a motion plays with: a module's description of the model owning this file
    // (<model>.ogf, <model>.omf) changes them later (CKinematicsAnimated::describe_motions).
    xr_vector<pcstr> names(m_mdefs.size(), "?");
    for (const auto& [motion_name, index] : m_motion_map)
        if (index < names.size())
            names[index] = motion_name.c_str();
    xr_string stem = N;
    if (const size_t dot = stem.rfind('.'); dot != xr_string::npos)
        stem.erase(dot);
    const XMS::Assets::Model* described = XMS::Assets::FindModel(stem.c_str());
    const auto plays_with = [&](u16 index) {
        u16 flags = m_mdefs[index].flags;
        if (described)
            for (const XMS::Assets::Animation& row : described->animations)
                if (!xr_stricmp(row.name.c_str(), names[index]))
                    flags = u16((flags | row.set) & ~row.clear);
        return flags;
    };
    xr_vector<anim_loop::RawTrack> raw;
    xr_vector<anim_loop::BuiltTrack> built;
    xr_vector<u16> raw_bones;
    // the track of each track's parent bone, for a motion that has them all
    xr_vector<u16> track_parents(bones->size(), u16(-1));
    for (u32 i = 0; i < bones->size(); ++i)
        for (u32 p = 0; p < bones->size(); ++p)
            if (rm_bones[p] == bones->at(rm_bones[i])->GetParentID())
                track_parents[i] = u16(p);

    // load motions
    for (u16 m_idx = 0; m_idx < (u16)dwCNT; m_idx++)
    {
        string128 mname;
        R_ASSERT(MS->find_chunk(m_idx + 1));
        MS->r_stringZ(mname, sizeof(mname));
#ifdef _DEBUG
        // sanity check
        xr_strlwr(mname);
        accel_map::iterator I = m_motion_map.find(mname);
        VERIFY3(I != m_motion_map.end(), "Can't find motion:", mname);
        VERIFY3(I->second == m_idx, "Invalid motion index:", mname);
#endif
        const u32 dwLen = MS->r_u32();
        // The motion's tracks are read first and created after: a cycle's seam may be rebuilt
        // (LoopSeam.h).
        raw.clear();
        raw_bones.clear();
        bool legacy = false;
        for (u32 i = 0; i < bones->size(); i++)
        {
            const u16 bone_id = rm_bones[i];
            VERIFY2(bone_id != BI_NONE, "Invalid remap index.");

            const bool missingTrack = MS->elapsed() < intptr_t(sizeof(u8));
            const u8 flags = missingTrack ? 0 : *static_cast<const u8*>(MS->pointer());
            size_t trackSize = sizeof(flags);
            trackSize += flags & flRKeyAbsent ? sizeof(CKeyQR) : sizeof(u32) + size_t(dwLen) * sizeof(CKeyQR);
            if (flags & flTKeyPresent)
            {
                trackSize += sizeof(u32);
                trackSize += size_t(dwLen) * (flags & flTKey16IsBit ? sizeof(CKeyQT16) : sizeof(CKeyQT8));
                trackSize += 2 * sizeof(Fvector);
            }
            else
            {
                trackSize += sizeof(Fvector);
            }

            // Some legacy OMF files omit unchanged trailing bone tracks.
            if (missingTrack || size_t(MS->elapsed()) < trackSize)
            {
                Msg("* Legacy motion '%s' in '%s' stores %zu of %zu bone tracks; using bind pose for the remainder.",
                    mname, N, i, bones->size());
                for (u32 missing = i; missing < bones->size(); ++missing)
                {
                    const u16 missingBoneId = rm_bones[missing];
                    VERIFY2(missingBoneId != BI_NONE, "Invalid remap index.");
                    const CBoneData& bone = *bones->at(missingBoneId);
                    CMotion& fallback = m_motions[bone.name][m_idx];
                    fallback.set_count(dwLen);
                    fallback.set_flags(flRKeyAbsent);

                    Fquaternion rotation;
                    rotation.set(bone.bind_transform);
                    CKeyQR rotationKey{
                        s16(clampr(iFloor(rotation.x * KEY_Quant), -32767, 32767)),
                        s16(clampr(iFloor(rotation.y * KEY_Quant), -32767, 32767)),
                        s16(clampr(iFloor(rotation.z * KEY_Quant), -32767, 32767)),
                        s16(clampr(iFloor(rotation.w * KEY_Quant), -32767, 32767)),
                    };
                    fallback._keysR.create(crc32(&rotationKey, sizeof(rotationKey)), 1, &rotationKey);
                    fallback._initT.set(bone.bind_transform.c);
                    fallback._sizeT.set(0.f, 0.f, 0.f);
                }
                break;
            }

            anim_loop::RawTrack& t = raw.emplace_back();
            raw_bones.push_back(bone_id);
            t.flags = MS->r_u8();
            if (t.flags & flRKeyAbsent)
            {
                t.r = static_cast<const CKeyQR*>(MS->pointer());
                MS->advance(1 * sizeof(CKeyQR));
            }
            else
            {
                MS->r_u32(); // crc of the keys: recomputed below, the count may change
                t.r = static_cast<const CKeyQR*>(MS->pointer());
                MS->advance(dwLen * sizeof(CKeyQR));
            }
            if (t.flags & flTKeyPresent)
            {
                MS->r_u32();
                t.t = MS->pointer();
                MS->advance(dwLen * (t.flags & flTKey16IsBit ? sizeof(CKeyQT16) : sizeof(CKeyQT8)));
                MS->r_fvector3(t.size_t_);
                MS->r_fvector3(t.init_t);
            }
            else
            {
                MS->r_fvector3(t.init_t);
            }
        }
        // the bind-pose fallback above made the remaining tracks itself
        legacy = raw.size() < bones->size();

        anim_loop::Result closed;
        built.assign(raw.size(), {});
        if (!legacy && anim_loop::Enabled() && m_idx < m_mdefs.size())
            closed = anim_loop::Close(raw, track_parents, dwLen, plays_with(m_idx), built);
        const u32 count = dwLen;
        if (loop_log && (closed.rebuilt || closed.resting || closed.parted))
            Msg("* [anim-loop] %s [%s]: %u frame(s), %u channel(s) rebuilt, seam kink %.1f -> %.1f of the clip's own, "
                "%u kinked channel(s) at rest on one side left%s", N, m_idx < names.size() ? names[m_idx] : "?", count,
                closed.rebuilt, closed.worst_before, closed.worst_after, closed.resting,
                closed.parted ? ", left as the file has it: the rebuild would part bones it holds together" : "");

        for (size_t i = 0; i < raw.size(); ++i)
        {
            const anim_loop::RawTrack& t = raw[i];
            const anim_loop::BuiltTrack& b = built[i];
            CMotion& M = m_motions[bones->at(raw_bones[i])->name][m_idx];
            M.set_count(count);
            u8 flags = t.flags;
            if (b.pos)
                flags |= flTKey16IsBit;
            M.set_flags(flags);

            if (t.flags & flRKeyAbsent)
                M._keysR.create(crc32(t.r, sizeof(CKeyQR)), 1, const_cast<CKeyQR*>(t.r));
            else if (b.rot)
                M._keysR.create(crc32(b.r.data(), u32(count * sizeof(CKeyQR))), count, const_cast<CKeyQR*>(b.r.data()));
            else
                M._keysR.create(crc32(t.r, u32(count * sizeof(CKeyQR))), count, const_cast<CKeyQR*>(t.r));

            if (t.flags & flTKeyPresent)
            {
                if (b.pos)
                {
                    M._keysT16.create(crc32(b.t.data(), u32(count * sizeof(CKeyQT16))), count, const_cast<CKeyQT16*>(b.t.data()));
                    M._sizeT = b.size_t_;
                    M._initT = b.init_t;
                }
                else
                {
                    if (t.flags & flTKey16IsBit)
                    {
                        auto* keys = static_cast<CKeyQT16*>(const_cast<void*>(t.t));
                        M._keysT16.create(crc32(keys, u32(count * sizeof(CKeyQT16))), count, keys);
                    }
                    else
                    {
                        auto* keys = static_cast<CKeyQT8*>(const_cast<void*>(t.t));
                        M._keysT8.create(crc32(keys, u32(count * sizeof(CKeyQT8))), count, keys);
                    }
                    M._sizeT = t.size_t_;
                    M._initT = t.init_t;
                }
            }
            else
            {
                M._initT = t.init_t;
            }
        }
    }
    // Msg("Motions %d/%d %4d/%4d/%d, %s",p_cnt,m_cnt, m_load,m_total,m_r,N);
    MS->close();

    return bRes;
}

MotionVec* motions_value::bone_motions(const shared_str& bone_name)
{
    const auto I = m_motions.find(bone_name);
    // VERIFY (I != m_motions.end());
    if (I == m_motions.end())
        return nullptr;

    return &(*I).second;
}
//-----------------------------------
motions_container::motions_container() {}
// extern shared_str s_bones_array_const;
motions_container::~motions_container()
{
    // clean (false);
    // clean (true);
    // dump ();
    VERIFY(container.empty());
    // Igor:
    // s_bones_array_const = 0;
}

bool motions_container::has(shared_str key) { return (container.find(key) != container.end()); }
motions_value* motions_container::dock(shared_str key, IReader* data, vecBones* bones)
{
    motions_value* result = nullptr;
    const auto I = container.find(key);
    if (I != container.end())
        result = I->second;
    if (nullptr == result)
    {
        // loading motions
        VERIFY(data);
        result = xr_new<motions_value>();
        result->m_dwReference = 0;
        const BOOL bres = result->load(key.c_str(), data, bones);
        if (bres)
            container.insert(std::make_pair(key, result));
        else
            xr_delete(result);
    }
    return result;
}
void motions_container::clean(bool force_destroy)
{
    auto it = container.begin();
    const auto _E = container.end();
    if (force_destroy)
    {
        for (; it != _E; ++it)
        {
            motions_value* sv = it->second;
            xr_delete(sv);
        }
        container.clear();
    }
    else
    {
        for (; it != _E;)
        {
            motions_value* sv = it->second;
            if (0 == sv->m_dwReference)
            {
                const auto i_current = it;
                const auto i_next = ++it;
                xr_delete(sv);
                container.erase(i_current);
                it = i_next;
            }
            else
            {
                ++it;
            }
        }
    }
}
void motions_container::dump()
{
    auto it = container.begin();
    const auto _E = container.end();
    Log("--- motion container --- begin:");
    size_t sz = sizeof(*this);
    for (u32 k = 0; it != _E; k++, ++it)
    {
        sz += it->second->mem_usage();
        Msg("#%3d: [%3d/%5d Kb] - %s", k, it->second->m_dwReference, it->second->mem_usage() / 1024, it->first.c_str());
    }
    Msg("--- items: %zu, mem usage: %zu Kb ", container.size(), sz / 1024);
    Log("--- motion container --- end.");
}

//////////////////////////////////////////////////////////////////////////
// High level control
void CMotionDef::Load(IReader* MP, u32 fl, u16 version)
{
    // params
    bone_or_part = MP->r_u16(); // bCycle?part_id:bone_id;
    motion = MP->r_u16(); // motion_id
    speed = Quantize(MP->r_float());
    power = Quantize(MP->r_float());
    accrue = Quantize(MP->r_float());
    falloff = Quantize(MP->r_float());
    flags = (u16)fl;
    // Zero authored accrue previously wrapped falloff to the maximum quantized rate.
    if (!(flags & esmFX) && accrue && (falloff >= accrue))
        falloff = u16(accrue - 1);

    if (version >= 4)
    {
        const u32 cnt = MP->r_u32();
        if (cnt > 0)
        {
            marks.resize(cnt);

            for (u32 i = 0; i < cnt; ++i)
                marks[i].Load(MP);
        }
    }
}

bool CMotionDef::StopAtEnd() { return !!(flags & esmStopAtEnd); }
bool shared_motions::create(shared_str key, IReader* data, vecBones* bones)
{
    motions_value* v = g_pMotionsContainer->dock(key, data, bones);
    if (nullptr != v)
        v->m_dwReference++;
    destroy();
    p_ = v;
    return (nullptr != v);
}

bool shared_motions::create(shared_motions const& rhs)
{
    motions_value* v = rhs.p_;
    if (nullptr != v)
        v->m_dwReference++;
    destroy();
    p_ = v;
    return (nullptr != v);
}

const motion_marks::interval* motion_marks::pick_mark(const float& t) const
{
    C_ITERATOR it = intervals.begin();
    const C_ITERATOR it_e = intervals.end();

    for (; it != it_e; ++it)
    {
        const interval& I = (*it);
        if (I.first <= t && I.second >= t)
            return &I;

        if (I.first > t)
            break;
    }
    return nullptr;
}

bool motion_marks::is_mark_between(float const& t0, float const& t1) const
{
    VERIFY(t0 <= t1);

    C_ITERATOR i = intervals.begin();
    const C_ITERATOR e = intervals.end();
    for (; i != e; ++i)
    {
        VERIFY((*i).first <= (*i).second);

        if ((*i).first == t0)
            return (true);

        if ((*i).first > t0)
        {
            if ((*i).second <= t1)
                return (true);

            if ((*i).first <= t1)
                return (true);

            return (false);
        }

        if ((*i).second < t0)
            continue;

        if ((*i).second == t0)
            return (true);

        return (true);
    }

    return (false);
}

float motion_marks::time_to_next_mark(float time) const
{
    C_ITERATOR i = intervals.begin();
    const C_ITERATOR e = intervals.end();
    float result_dist = FLT_MAX;
    for (; i != e; ++i)
    {
        const float dist = (*i).first - time;
        if (dist > 0.f && dist < result_dist)
            result_dist = dist;
    }
    return result_dist;
}

void motion_marks::Load(IReader* R)
{
    xr_string tmp;
    R->r_string(tmp);
    name = tmp.c_str();
    const u32 cnt = R->r_u32();
    intervals.resize(cnt);
    for (u32 i = 0; i < cnt; ++i)
    {
        interval& item = intervals[i];
        item.first = R->r_float();
        item.second = R->r_float();
    }
}

void motion_marks::Save(IWriter* W)
{
    W->w_string(name.c_str());
    const u32 cnt = intervals.size();
    W->w_u32(cnt);
    for (u32 i = 0; i < cnt; ++i)
    {
        const interval& item = intervals[i];
        W->w_float(item.first);
        W->w_float(item.second);
    }
}
