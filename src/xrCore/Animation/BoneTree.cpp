// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Animation/BoneTree.h"

BoneTree::BoneTree(const xr_vector<CBoneData*>& bones, const u16 root) : m_places(bones.size())
{
    m_joints.reserve(bones.size());
    add(*bones[root], BI_NONE);
}

u16 BoneTree::add(const CBoneData& bone, const u16 parent)
{
    const u16 id = bone.GetSelfID();
    m_places[id].first = u16(m_joints.size());
    m_joints.push_back({id, parent});
    u16 count = 1;
    for (const CBoneData* const child : bone.children)
        count += add(*child, id);
    return m_places[id].count = count;
}
