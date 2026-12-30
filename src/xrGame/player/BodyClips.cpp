// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/BodyClips.h"

namespace
{
shared_str twin_of(const shared_str& bone)
{
    string128 name;
    xr_strcpy(name, bone.c_str());
    if (pstr const left = strstr(name, "_l_"))
        left[1] = 'r';
    else if (pstr const right = strstr(name, "_r_"))
        right[1] = 'l';
    return name;
}

// The bones of a biped are turned so that those of the two sides differ by their second axis alone.
void mirror(Fmatrix& bone, bool first)
{
    bone.i.y = -bone.i.y;
    bone.j.x = -bone.j.x;
    bone.j.z = -bone.j.z;
    bone.k.y = -bone.k.y;
    if (!first)
    {
        bone.c.y = -bone.c.y;
        return;
    }
    // Its own axes are mirrored that way, and the space of the body from left to right.
    for (Fvector* const row : {&bone.i, &bone.j, &bone.k})
        *row = {-row->x, -row->y, row->z};
    bone.c.x = -bone.c.x;
}
} // namespace

bool BodyClips::Load(pcstr file)
{
    string_path path;
    if (!FS.exist(path, "$game_meshes$", file))
    {
        Msg("! there are no motions %s", file);
        return false;
    }
    IReader* data = FS.r_open(path);
    const bool read = data && Load(file, *data);
    if (data)
        FS.r_close(data);
    return read;
}

bool BodyClips::Load(pcstr name, IReader& data)
{
    if (!m_motions.load(name, data, {}))
        return false;
    const xr_vector<shared_str>& bones = Bones();
    if (bones.size() > BoneSet::capacity)
    {
        Msg("! %s: a body of %zu bones is more than there can be", name, bones.size());
        return false;
    }
    m_twins.clear();
    for (const shared_str& bone : bones)
    {
        const auto twin = std::ranges::find(bones, twin_of(bone));
        m_twins.push_back(u16(twin == bones.end() ? m_twins.size() : size_t(twin - bones.begin())));
    }
    return true;
}

std::optional<u32> BodyClips::Find(const shared_str& clip) const
{
    const auto found = m_motions.m_motion_map.find(clip);
    if (found == m_motions.m_motion_map.end() || !m_motions.m_clips.whole(found->second))
        return {};
    return found->second;
}

void BodyClips::Pose(u32 clip, float seconds, bool mirrored, std::span<Fmatrix> bones) const
{
    const ClipSet& clips = m_motions.m_clips;
    const u32 count = u32(Bones().size());
    R_ASSERT(bones.size() == count);
    u16 numbers[ClipSet::key_count];
    u8 wanted[ClipSet::key_count];
    BoneKey keys[ClipSet::key_count];
    for (u32 bone = 0; bone < ClipSet::key_count; ++bone)
    {
        numbers[bone] = u16(bone);
        wanted[bone] = bone < count;
    }
    const float last = float(clips.frames(clip) - 1) / SAMPLE_FPS;
    clips.sample(clip, clips.at(clip, clampr(seconds, 0.f, last)), numbers, wanted, keys);
    for (u32 bone = 0; bone < count; ++bone)
    {
        const BoneKey& key = keys[mirrored ? m_twins[bone] : bone];
        bones[bone].mk_xform(key.Q, key.T);
        if (mirrored)
            mirror(bones[bone], !bone);
    }
}
