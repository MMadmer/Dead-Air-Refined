// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The clips of whole bodies: how every bone of a body stands at every moment. They are read from a file of motions for no
// model in particular, and whoever shows one puts it over what the model does by itself.
#pragma once

#include "xrCore/Animation/SkeletonMotions.hpp"

#include <optional>
#include <span>

class BodyClips
{
public:
    // Of the folder of the meshes. False when there is no such file or nothing in it can be read.
    bool Load(pcstr file);
    bool Load(pcstr name, IReader& data);

    std::optional<u32> Find(const shared_str& clip) const;
    const xr_vector<shared_str>& Bones() const { return m_motions.m_tracks; }
    // Every bone on the one it hangs on, and the first one in the space of the body, which stands at zero and looks along z.
    // Past the end the last pose stays. `mirrored` is the pose of who does it the other way round.
    void Pose(u32 clip, float seconds, bool mirrored, std::span<Fmatrix> bones) const;

private:
    motions_value m_motions;
    xr_vector<u16> m_twins; // of every bone the same one of the other side
};
