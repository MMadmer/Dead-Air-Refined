//---------------------------------------------------------------------------
#include "stdafx.h"
#pragma hdrstop

#include "SkeletonMotions.hpp"
#include "LoopSeam.h"
#include "xrCore/Hitches.h"
#include "xrCore/XMS/xms_assets.h"

#include "AnimationBlendSettings.hpp"
#include "FMesh.hpp"
#include "Motion.hpp"
#include "Include/xrRender/Kinematics.h"

#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <memory>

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
    if (xr_stricmp(curve, "linear") == 0)
        g_curve = Linear;
    else if (xr_stricmp(curve, "smooth") == 0)
        g_curve = Smooth;
    else
    {
        Msg("! [%s] invalid curve = '%s'; using smooth", Section, curve);
        g_curve = Smooth;
    }
}
}

void CMotion::stand(const Fmatrix& pose, u32 frames)
{
    set_count(frames);
    set_flags(flRKeyAbsent);
    Fquaternion rotation;
    rotation.set(pose);
    const CKeyQR key{
        s16(clampr(iFloor(rotation.x * KEY_Quant), -32767, 32767)),
        s16(clampr(iFloor(rotation.y * KEY_Quant), -32767, 32767)),
        s16(clampr(iFloor(rotation.z * KEY_Quant), -32767, 32767)),
        s16(clampr(iFloor(rotation.w * KEY_Quant), -32767, 32767)),
    };
    _keysR.create(crc32(&key, sizeof(key)), 1, &key);
    _initT.set(pose.c);
    _sizeT.set(0.f, 0.f, 0.f);
}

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

void CPartition::load(IKinematics* V, pcstr model_name, const xr_vector<motion_part>& parts)
{
    R_ASSERT3(parts.size() <= MAX_PARTS, "Too many parts in the motions of", model_name);
    for (size_t i = 0; i < parts.size(); ++i)
    {
        P[i].Name = parts[i].name;
        for (const shared_str& bone : parts[i].bones)
            if (const u16 id = V->LL_BoneID(bone); id != BI_NONE)
                P[i].bones.push_back(id);
    }

    string_path fn, fn_full;
    xr_strcpy(fn, sizeof(fn), model_name);
    if (strext(fn))
        *strext(fn) = 0;
    xr_strcat(fn, sizeof(fn), ".ltx");

    FS.update_path(fn_full, "$game_meshes$", fn);

    CInifile ini(fn_full, true, true, false);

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
                const u16 bid = V->LL_BoneID(I.first.c_str());
                if (bid == BI_NONE)
                    Msg("! %s: the model has no bone '%s'", fn, I.first.c_str());
                else
                    P[i].bones.push_back(bid);
            }
        }
    }
}

namespace
{
u16 find_bone_id(const vecBones& bones, const shared_str& name)
{
    for (u16 i = 0; i < u16(bones.size()); i++)
        if (bones[i]->name == name)
            return i;
    return BI_NONE;
}
}

//-----------------------------------------------------------------------
bool motions_value::load(pcstr N, IReader& data, const vecBones& bones)
{
    const Hitches::Scope work(Hitches::Work::Motions, N);
    static const bool extraLog = strstr(Core.Params, "-extralog");
    if (extraLog)
        Msg("Loading motion %s", N);

    m_id = N;

    const auto close = [](IReader* chunk) { chunk->close(); };
    const std::unique_ptr<IReader, decltype(close)> MP(data.open_chunk(OGF_S_SMPARAMS)), MS(data.open_chunk(OGF_S_MOTIONS));
    if (!MP || !MS)
        return false;

    u32 dwCNT = 0;
    MS->r_chunk_safe(0, &dwCNT, sizeof(dwCNT));
    VERIFY(dwCNT < 0x3FFF); // MotionID 2 bit - slot, 14 bit - motion index
    // Every motion is a chunk: its number and its size at least.
    dwCNT = u32(std::min<size_t>(dwCNT, MS->length() / (2 * sizeof(u32))));
    m_frames.resize(dwCNT);

    // Each track of the file: its bone's tracks here, and that bone in the skeleton at hand, which may lack it.
    xr_vector<MotionVec*> track_of;
    xr_vector<u16> rm_bones;
    string128 buf;

    const u16 vers = MP->r_u16();
    R_ASSERT3(vers <= xrOGF_SMParamsVersion, "Invalid OGF/OMF version:", N);

    // partitions
    m_parts.resize(MP->fits(MP->r_u16(), sizeof(char) + sizeof(u16)));
    for (motion_part& part : m_parts)
    {
        MP->r_stringZ(buf, sizeof(buf));
        part.name = xr_strlwr(buf);
        part.bones.resize(MP->fits(MP->r_u16(), sizeof(char) + sizeof(u32)));
        for (shared_str& bone : part.bones)
        {
            MP->r_stringZ(buf, sizeof(buf));
            bone = buf;
            const u16 m_idx = u16(MP->r_u32());
            if (m_idx >= rm_bones.size())
            {
                rm_bones.resize(m_idx + 1u, BI_NONE);
                track_of.resize(m_idx + 1u);
            }
            rm_bones[m_idx] = find_bone_id(bones, bone);
            if (rm_bones[m_idx] == BI_NONE)
                Msg("! %s: the model has no bone '%s', its tracks move nothing", N, buf);
            MotionVec& tracks = m_motions[bone];
            tracks.resize(dwCNT);
            track_of[m_idx] = &tracks;
        }
    }

    // motion defs (cycle&fx)
    const u16 mot_count = u16(MP->fits(MP->r_u16(), sizeof(char) + sizeof(u32) + 2 * sizeof(u16) + 4 * sizeof(float)));
    m_mdefs.resize(mot_count);
    xr_vector<shared_str> names(mot_count);
    for (u16 mot_i = 0; mot_i < mot_count; mot_i++)
    {
        MP->r_stringZ(buf, sizeof(buf));
        const shared_str nm = xr_strlwr(buf);
        const u32 dwFlags = MP->r_u32();
        m_mdefs[mot_i].Load(MP.get(), dwFlags, vers);
        names[mot_i] = nm;
        if (mot_i >= dwCNT)
        {
            Msg("! %s: the file has no tracks for its motion '%s'", N, nm.c_str());
            continue;
        }
        (dwFlags & esmFX ? m_fx : m_cycle).emplace(nm, mot_i);
        m_motion_map.emplace(nm, mot_i);
    }

    // A module's description of the model this file is the own one of (<model>.ogf, <model>.omf) sets the speed and the
    // flags of its motions.
    xr_string stem = N;
    if (const size_t dot = stem.rfind('.'); dot != xr_string::npos)
        stem.erase(dot);
    if (const XMS::Assets::Model* described = XMS::Assets::FindModel(stem.c_str()))
    {
        for (const XMS::Assets::Animation& row : described->animations)
        {
            for (u16 mot_i = 0; mot_i < mot_count; ++mot_i)
            {
                if (xr_stricmp(row.name.c_str(), names[mot_i].c_str()))
                    continue;
                CMotionDef& def = m_mdefs[mot_i];
                if (row.has_speed)
                    def.speed = def.Quantize(row.speed);
                def.flags = u16((def.flags | row.set) & ~row.clear);
            }
        }
    }

    static const bool loop_log = strstr(Core.Params, "-anim_loop_log");
    xr_vector<anim_loop::RawTrack> raw;
    xr_vector<anim_loop::BuiltTrack> built;
    // the track of each track's parent bone, for a motion that has them all
    const u32 tracks = u32(rm_bones.size());
    xr_vector<u16> track_of_bone(bones.size(), u16(-1)), track_parents(tracks, u16(-1));
    for (u32 i = 0; i < tracks; ++i)
        if (rm_bones[i] != BI_NONE)
            track_of_bone[rm_bones[i]] = u16(i);
    for (u32 i = 0; i < tracks; ++i)
        if (rm_bones[i] != BI_NONE)
            if (const u16 parent = bones[rm_bones[i]]->GetParentID(); parent < track_of_bone.size())
                track_parents[i] = track_of_bone[parent];

    m_mdefs.resize(dwCNT);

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
        const u32 frames = MS->r_u32();
        const u32 dwLen = std::max(frames, 1u);
        m_frames[m_idx] = dwLen;
        // The motion's tracks are read first and created after: a cycle's seam may be rebuilt
        // (LoopSeam.h).
        raw.clear();
        bool legacy = false;
        for (u32 i = 0; i < tracks; i++)
        {
            const bool missingTrack = !frames || MS->eof();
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
                    mname, N, size_t(i), size_t(tracks));
                for (u32 missing = i; missing < tracks; ++missing)
                {
                    const u16 bone_id = rm_bones[missing];
                    if (track_of[missing])
                        (*track_of[missing])[m_idx].stand(
                            bone_id == BI_NONE ? Fidentity : bones[bone_id]->bind_transform, dwLen);
                }
                break;
            }

            anim_loop::RawTrack& t = raw.emplace_back();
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
        legacy = raw.size() < tracks;

        anim_loop::Result closed;
        built.assign(raw.size(), {});
        if (!legacy && anim_loop::Enabled() && m_idx < m_mdefs.size())
            closed = anim_loop::Close(raw, track_parents, dwLen, m_mdefs[m_idx].flags, built);
        const u32 count = dwLen;
        if (loop_log && (closed.rebuilt || closed.resting || closed.parted))
            Msg("* [anim-loop] %s [%s]: %u frame(s), %u channel(s) rebuilt, seam kink %.1f -> %.1f of the clip's own, "
                "%u kinked channel(s) at rest on one side left%s", N, m_idx < names.size() ? names[m_idx].c_str() : "?", count,
                closed.rebuilt, closed.worst_before, closed.worst_after, closed.resting,
                closed.parted ? ", left as the file has it: the rebuild would part bones it holds together" : "");

        for (size_t i = 0; i < raw.size(); ++i)
        {
            if (!track_of[i])
                continue;
            const anim_loop::RawTrack& t = raw[i];
            const anim_loop::BuiltTrack& b = built[i];
            CMotion& M = (*track_of[i])[m_idx];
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
    m_bytes = mem_usage();
    return true;
}

MotionVec* motions_value::bone_motions(const shared_str& bone_name)
{
    const auto I = m_motions.find(bone_name);
    if (I == m_motions.end())
        return nullptr;

    return &(*I).second;
}

size_t motions_value::mem_usage() const
{
    size_t bytes = sizeof(*this) + m_motion_map.size() * 6 + m_frames.size() * sizeof(u32);
    for (const CMotionDef& def : m_mdefs)
        bytes += def.mem_usage();
    for (const auto& [bone, tracks] : m_motions)
        for (const CMotion& track : tracks)
            bytes += track.mem_usage();
    return bytes;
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
        const u32 cnt = u32(MP->fits(MP->r_u32(), 2 * sizeof(char) + sizeof(u32)));
        if (cnt > 0)
        {
            marks.resize(cnt);

            for (u32 i = 0; i < cnt; ++i)
                marks[i].Load(MP);
        }
    }
}

bool CMotionDef::StopAtEnd() { return !!(flags & esmStopAtEnd); }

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
    const u32 cnt = u32(R->fits(R->r_u32(), 2 * sizeof(float)));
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
