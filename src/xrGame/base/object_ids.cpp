// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/object_ids.h"

void ObjectIds::Reset()
{
    for (u32 id = 0; id < m_next.size(); ++id)
    {
        m_next[id] = u16(id + 1);
        m_previous[id] = u16(id - 1);
    }
    m_free = Invalid;
    m_last_new = Invalid - 1;
}

u16 ObjectIds::Take()
{
    const u16 id = m_next[Invalid];
    if (id != Invalid)
        Unlink(id);
    return id;
}

bool ObjectIds::Take(const u16 id)
{
    if (id == Invalid || !IsFree(id))
        return false;
    Unlink(id);
    return true;
}

void ObjectIds::GiveBack(const u16 id)
{
    VERIFY(id != Invalid && !IsFree(id));
    if (id == Invalid || IsFree(id))
        return;

    const u16 last = m_previous[Invalid];
    m_next[last] = id;
    m_previous[id] = last;
    m_next[id] = Invalid;
    m_previous[Invalid] = id;
    ++m_free;
}

xr_vector<u16> ObjectIds::GivenBack(const size_t limit) const
{
    xr_vector<u16> ids;
    for (u16 id = m_previous[Invalid]; id != m_last_new && id != Invalid && ids.size() < limit; id = m_previous[id])
        ids.push_back(id);
    std::reverse(ids.begin(), ids.end());
    return ids;
}

void ObjectIds::HandOutLast(const std::span<const u16> ids)
{
    for (const u16 id : ids)
    {
        if (Take(id))
            GiveBack(id);
    }
}

void ObjectIds::Unlink(const u16 id)
{
    if (m_last_new == id)
        m_last_new = m_previous[id];
    m_next[m_previous[id]] = m_next[id];
    m_previous[m_next[id]] = m_previous[id];
    m_next[id] = m_previous[id] = id;
    --m_free;
}
