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

#include <algorithm>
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
    if (parts.size() > MAX_PARTS)
        Msg("! %s: its motions play on %zu parts of the body, the game takes the first %u", model_name, parts.size(), MAX_PARTS);
    for (size_t i = 0; i < std::min(parts.size(), size_t(MAX_PARTS)); ++i)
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

struct CloseReader
{
    void operator()(IReader* reader) const { reader->close(); }
};
using Chunk = std::unique_ptr<IReader, CloseReader>;

class MotionsReader
{
public:
    MotionsReader(motions_value& set, pcstr name, const vecBones& skeleton)
        : m_set(set), m_name(name), m_skeleton(skeleton)
    {
    }

    bool read(IReader& data)
    {
        const Chunk params(data.open_chunk(OGF_S_SMPARAMS)), keys(data.open_chunk(OGF_S_MOTIONS));
        if (!params || !keys)
            return false;
        keys->r_chunk_safe(0, &m_count, sizeof(m_count));
        if (m_count >= BI_NONE)
        {
            Msg("! %s: the file claims %u motions, it can have %u", m_name, m_count, BI_NONE - 1u);
            return false;
        }
        const u16 version = params->r_u16();
        if (version > xrOGF_SMParamsVersion)
        {
            Msg("! %s: its motions are of version %u, the game reads them up to %u", m_name, version, xrOGF_SMParamsVersion);
            return false;
        }
        read_parts(*params);
        read_definitions(*params, version);
        describe();
        find_parents();

        m_set.m_clips.reserve(keys->length());
        for (u32 motion = 0; motion < m_count; ++motion)
            read_clip(*keys, motion);
        m_set.m_clips.finish();
        return true;
    }

private:
    static constexpr u16 none = u16(-1);

    bool ends(const IReader& params, pcstr inside) const
    {
        if (params.elapsed() > 0)
            return false;
        Msg("! %s: the file ends inside its %s, the rest of them is left out", m_name, inside);
        return true;
    }

    // The parts name the bone of every track the motions have. A bone named twice has the later one of its tracks.
    void read_parts(IReader& params)
    {
        string128 text;
        xr_map<shared_str, u16> numbers;
        const u16 parts = params.r_u16();
        for (u16 i = 0; i < parts && !ends(params, "parts"); ++i)
        {
            motion_part& part = m_set.m_parts.emplace_back();
            params.r_stringZ(text, sizeof(text));
            part.name = xr_strlwr(text);
            const u16 bones = params.r_u16();
            for (u16 j = 0; j < bones && !ends(params, "parts"); ++j)
            {
                params.r_stringZ(text, sizeof(text));
                const shared_str bone = text;
                part.bones.push_back(bone);
                const auto [known, fresh] = numbers.emplace(bone, u16(m_set.m_tracks.size()));
                if (fresh)
                    m_set.m_tracks.push_back(bone);
                const u16 stored = u16(params.r_u32());
                if (stored >= m_stored.size())
                    m_stored.resize(stored + size_t(1), none);
                m_stored[stored] = known->second;
            }
        }
        if (const auto lost = std::count(m_stored.begin(), m_stored.end(), none))
            Msg("! %s: %u of its %u tracks belong to no bone", m_name, u32(lost), u32(m_stored.size()));
    }

    void read_definitions(IReader& params, const u16 version)
    {
        string128 text;
        const u16 count = params.r_u16();
        m_set.m_mdefs.resize(m_count);
        m_names.resize(m_count);
        for (u16 motion = 0; motion < count && !ends(params, "motions' settings"); ++motion)
        {
            params.r_stringZ(text, sizeof(text));
            const shared_str name = xr_strlwr(text);
            const u32 flags = params.r_u32();
            CMotionDef extra;
            (motion < m_count ? m_set.m_mdefs[motion] : extra).Load(&params, flags, version);
            if (motion >= m_count)
            {
                Msg("! %s: the file has no tracks for its motion '%s'", m_name, name.c_str());
                continue;
            }
            m_names[motion] = name;
            (flags & esmFX ? m_set.m_fx : m_set.m_cycle).emplace(name, motion);
            m_set.m_motion_map.emplace(name, motion);
        }
    }

    // A module's description of the model this file is the own one of (<model>.ogf, <model>.omf) sets the speed and the
    // flags of its motions.
    void describe()
    {
        xr_string stem = m_name;
        if (const size_t dot = stem.rfind('.'); dot != xr_string::npos)
            stem.erase(dot);
        const XMS::Assets::Model* const described = XMS::Assets::FindModel(stem.c_str());
        if (!described)
            return;
        for (const XMS::Assets::Animation& row : described->animations)
        {
            for (u32 motion = 0; motion < m_count; ++motion)
            {
                if (!m_names[motion] || xr_stricmp(row.name.c_str(), m_names[motion].c_str()))
                    continue;
                CMotionDef& def = m_set.m_mdefs[motion];
                if (row.has_speed)
                    def.speed = def.Quantize(row.speed);
                def.flags = u16((def.flags | row.set) & ~row.clear);
            }
        }
    }

    // Of every stored track the one of its bone's parent, for a motion that has them all.
    void find_parents()
    {
        xr_vector<u16> bones(m_stored.size(), BI_NONE), stored_of(m_skeleton.size(), none);
        for (u16 track = 0; track < u16(m_set.m_tracks.size()); ++track)
        {
            const u16 bone = find_bone_id(m_skeleton, m_set.m_tracks[track]);
            if (bone == BI_NONE)
                Msg("! %s: the model has no bone '%s', its tracks move nothing", m_name, m_set.m_tracks[track].c_str());
            for (size_t i = 0; i < m_stored.size(); ++i)
            {
                if (m_stored[i] != track || bone == BI_NONE)
                    continue;
                bones[i] = bone;
                stored_of[bone] = u16(i);
            }
        }
        m_parents.assign(m_stored.size(), none);
        for (size_t i = 0; i < m_stored.size(); ++i)
        {
            if (bones[i] == BI_NONE)
                continue;
            if (const u16 parent = m_skeleton[bones[i]]->GetParentID(); parent != BI_NONE)
                m_parents[i] = stored_of[parent];
        }
    }

    // The tracks of one motion, as far as the file has them: some old files leave out the last ones, which stand still.
    void read_tracks(IReader& keys, const size_t end, const u32 frames)
    {
        const auto take = [&](const size_t size) {
            const void* const at = keys.pointer();
            keys.advance(size);
            return at;
        };
        m_raw.clear();
        while (m_raw.size() < m_stored.size() && size_t(keys.tell()) < end)
        {
            const u8 flags = *static_cast<const u8*>(keys.pointer());
            const bool turns = !(flags & flRKeyAbsent), moves = flags & flTKeyPresent;
            const size_t turn_bytes = (turns ? size_t(frames) : 1) * sizeof(CKeyQR);
            const size_t place_bytes = size_t(frames) * (flags & flTKey16IsBit ? sizeof(CKeyQT16) : sizeof(CKeyQT8));
            constexpr size_t checksum = sizeof(u32);
            const size_t size = sizeof(flags) + (turns ? checksum : 0) + turn_bytes +
                (moves ? checksum + place_bytes + 2 * sizeof(Fvector) : sizeof(Fvector));
            if (end - keys.tell() < size)
                return;

            anim_loop::RawTrack& track = m_raw.emplace_back();
            track.flags = keys.r_u8();
            keys.advance(turns ? checksum : 0);
            track.r = static_cast<const CKeyQR*>(take(turn_bytes));
            if (moves)
            {
                keys.advance(checksum);
                track.t = take(place_bytes);
                keys.r_fvector3(track.size_t_);
            }
            keys.r_fvector3(track.init_t);
        }
    }

    // One clip a motion, whatever is wrong with it: without its keys the model stands in it as it is bound.
    void read_clip(IReader& keys, const u32 motion)
    {
        const pcstr called = m_names[motion] ? m_names[motion].c_str() : "?";
        u32 frames = 0;
        size_t end = 0;
        if (const size_t size = keys.find_chunk(motion + 1))
        {
            end = keys.tell() + size;
            string128 name;
            keys.r_stringZ(name, sizeof(name));
            if (m_names[motion] && xr_stricmp(name, called))
                Msg("! %s: the keys of its motion '%s' are those of '%s'", m_name, called, name);
            frames = keys.r_u32();
        }
        constexpr u32 most_frames = 1 << 24;
        if (!frames || frames >= most_frames)
        {
            Msg("! %s: its motion '%s' has no keys the game can read", m_name, called);
            m_set.m_clips.add(1, {}, u32(m_set.m_tracks.size()));
            return;
        }

        read_tracks(keys, end, frames);
        const bool whole = m_raw.size() == m_stored.size();
        if (!whole)
            Msg("* %s: its motion '%s' stores %zu of %zu tracks, the other bones stand as the model is bound", m_name,
                called, m_raw.size(), m_stored.size());

        m_built.assign(m_raw.size(), {});
        if (whole && anim_loop::Enabled())
            close_loop(called, frames, m_set.m_mdefs[motion].flags);

        m_tracks.assign(m_set.m_tracks.size(), {});
        for (size_t i = 0; i < m_raw.size(); ++i)
        {
            if (m_stored[i] != none)
                m_tracks[m_stored[i]] = track(m_stored[i], m_raw[i], m_built[i]);
        }
        std::erase_if(m_tracks, [](const ClipSet::Track& track) { return !track.turns; });
        m_set.m_clips.add(frames, m_tracks, u32(m_set.m_tracks.size()));
    }

    void close_loop(pcstr called, const u32 frames, const u16 flags)
    {
        static const bool tell = strstr(Core.Params, "-anim_loop_log");
        const anim_loop::Result closed = anim_loop::Close(m_raw, m_parents, frames, flags, m_built);
        if (tell && (closed.rebuilt || closed.resting || closed.parted))
            Msg("* [anim-loop] %s [%s]: %u frame(s), %u channel(s) rebuilt, seam kink %.1f -> %.1f of the clip's own, "
                "%u kinked channel(s) at rest on one side left%s", m_name, called, frames, closed.rebuilt,
                closed.worst_before, closed.worst_after, closed.resting,
                closed.parted ? ", left as the file has it: the rebuild would part bones it holds together" : "");
    }

    static ClipSet::Track track(const u16 number, const anim_loop::RawTrack& raw, const anim_loop::BuiltTrack& built)
    {
        ClipSet::Track track{.number = number, .turns = built.rot ? built.r.data() : raw.r,
            .one_turn = (raw.flags & flRKeyAbsent) != 0, .scale = raw.size_t_, .base = raw.init_t};
        if (built.pos)
        {
            track.places = built.t.data();
            track.scale = built.size_t_;
            track.base = built.init_t;
        }
        else if (raw.t && raw.flags & flTKey16IsBit)
            track.places = static_cast<const CKeyQT16*>(raw.t);
        else if (raw.t)
            track.small_places = static_cast<const CKeyQT8*>(raw.t);
        return track;
    }

    motions_value& m_set;
    pcstr m_name;
    const vecBones& m_skeleton;
    u32 m_count{};
    xr_vector<shared_str> m_names; // of the motions
    xr_vector<u16> m_stored; // of every track in the order of the file, its number in the set
    xr_vector<u16> m_parents;
    xr_vector<anim_loop::RawTrack> m_raw;
    xr_vector<anim_loop::BuiltTrack> m_built;
    xr_vector<ClipSet::Track> m_tracks;
};
} // namespace

bool motions_value::load(pcstr N, IReader& data, const vecBones& bones)
{
    const Hitches::Scope work(Hitches::Work::Motions, N);
    static const bool extraLog = strstr(Core.Params, "-extralog");
    if (extraLog)
        Msg("Loading motion %s", N);

    m_id = N;
    if (!MotionsReader(*this, N, bones).read(data))
        return false;
    m_bytes = mem_usage();
    return true;
}

size_t motions_value::mem_usage() const
{
    size_t bytes = sizeof(*this) + m_motion_map.size() * 6 + m_tracks.capacity() * sizeof(shared_str) + m_clips.bytes();
    for (const CMotionDef& def : m_mdefs)
        bytes += def.mem_usage();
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
        const u32 cnt = MP->r_u32();
        for (u32 i = 0; i < cnt && MP->elapsed() > 0; ++i)
            marks.emplace_back().Load(MP);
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
    const u32 cnt = R->r_u32();
    for (u32 i = 0; i < cnt && R->elapsed() > 0; ++i)
    {
        interval& item = intervals.emplace_back();
        item.first = R->r_float();
        item.second = R->r_float();
    }
}

void motion_marks::Save(IWriter* W)
{
    W->w_string(name.c_str());
    const u32 cnt = u32(intervals.size());
    W->w_u32(cnt);
    for (u32 i = 0; i < cnt; ++i)
    {
        const interval& item = intervals[i];
        W->w_float(item.first);
        W->w_float(item.second);
    }
}
