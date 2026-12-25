// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/known_infos.h"

#include "Common/object_broker.h"

#include <algorithm>

bool KnownInfos::Add(const shared_str& id)
{
    if (!m_ids.insert(id).second)
        return false;
    m_order.push_back(id);
    ++m_revision;
    return true;
}

bool KnownInfos::Remove(const shared_str& id)
{
    // by value: `id` may be the very string of the list
    const shared_str gone = id;
    if (!m_ids.erase(gone))
        return false;
    m_order.erase(std::find(m_order.begin(), m_order.end(), gone));
    ++m_revision;
    return true;
}

void KnownInfos::Clear()
{
    m_order.clear();
    m_ids.clear();
    ++m_revision;
}

void KnownInfos::save(IWriter& stream) { save_data(m_order, stream); }

void KnownInfos::load(IReader& stream)
{
    xr_vector<shared_str> ids;
    load_data(ids, stream);

    Clear();
    m_order.reserve(ids.size());
    m_ids.reserve(ids.size());
    for (const shared_str& id : ids)
        Add(id);
}
