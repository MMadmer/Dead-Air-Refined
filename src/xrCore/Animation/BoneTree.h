// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Animation/BoneSet.h"
#include "xrCore/xrCore.h"

#include <span>

class CBoneData;

// The bones of a skeleton in the order they are placed in: every parent before what hangs on it, and what hangs on a bone
// right after it.
class BoneTree
{
public:
    struct Joint
    {
        u16 bone;
        u16 parent; // the root has none, BI_NONE
    };

    BoneTree(const xr_vector<CBoneData*>& bones, u16 root);

    u16 root() const { return m_joints.front().bone; }
    // The bone and all that hangs on it.
    std::span<const Joint> from(u16 bone) const
    {
        const Place& place = m_places[bone];
        return std::span(m_joints).subspan(place.first, place.count);
    }
    u16 parent(u16 bone) const { return m_joints[m_places[bone].first].parent; }

private:
    struct Place
    {
        u16 first{}, count{};
    };

    u16 add(const CBoneData& bone, u16 parent);

    xr_vector<Joint> m_joints;
    xr_vector<Place> m_places; // of every bone
};
