// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "FileIndex.h"
#include "xrCommon/xr_hash.h"

namespace
{
struct Reading
{
    SRWLOCK& lock;
    explicit Reading(SRWLOCK& it) : lock(it) { AcquireSRWLockShared(&lock); }
    ~Reading() { ReleaseSRWLockShared(&lock); }
};

struct Writing
{
    SRWLOCK& lock;
    explicit Writing(SRWLOCK& it) : lock(it) { AcquireSRWLockExclusive(&lock); }
    ~Writing() { ReleaseSRWLockExclusive(&lock); }
};

constexpr auto by_name = [](const CLocatorAPI::file* a, const CLocatorAPI::file* b) {
    return std::strcmp(a->name, b->name) < 0;
};
} // namespace

size_t CLocatorAPI::FileIndex::Hash::operator()(const std::string_view name) const { return xr_hash_string(name); }

CLocatorAPI::file* CLocatorAPI::FileIndex::find(const std::string_view name) const
{
    Reading reading(m_lock);
    const auto it = m_table.find(name);
    return it != m_table.end() && (*it)->order ? *it : nullptr;
}

pcstr CLocatorAPI::FileIndex::keep_name(const std::string_view name)
{
    const size_t size = name.size() + 1;
    if (m_names_left < size)
    {
        m_names_left = std::max(NAMES, size);
        m_names_end = m_names.emplace_back(std::make_unique_for_overwrite<char[]>(m_names_left)).get();
    }
    char* const kept = m_names_end;
    std::memcpy(kept, name.data(), name.size());
    kept[name.size()] = 0;
    m_names_end += size;
    m_names_left -= size;
    return kept;
}

CLocatorAPI::file* CLocatorAPI::FileIndex::add(const file& description, bool& added)
{
    VERIFY(description.order);
    Writing writing(m_lock);
    file* record;
    if (const auto it = m_table.find(std::string_view(description.name)); it != m_table.end())
    {
        record = *it;
        added = !record->order;
        const pcstr name = record->name;
        *record = description;
        record->name = name;
    }
    else
    {
        if (m_record_count == m_records.size() * RECORDS)
            m_records.emplace_back(std::make_unique<file[]>(RECORDS));
        record = &m_records.back()[m_record_count++ % RECORDS];
        *record = description;
        record->name = keep_name(description.name);
        m_table.insert(record);
        m_sorted.push_back(record);
        ++m_unsorted;
        added = true;
    }
    m_size += added;
    return record;
}

void CLocatorAPI::FileIndex::remove(file& record)
{
    Writing writing(m_lock);
    if (record.order)
        --m_size;
    record.order = 0;
}

void CLocatorAPI::FileIndex::sort()
{
    auto middle = m_sorted.end() - m_unsorted;
    if (m_unsorted > 64)
    {
        std::sort(middle, m_sorted.end(), by_name);
        std::inplace_merge(m_sorted.begin(), middle, m_sorted.end(), by_name);
    }
    else
    {
        for (; middle != m_sorted.end(); ++middle)
            std::rotate(std::upper_bound(m_sorted.begin(), middle, *middle, by_name), middle, middle + 1);
    }
    m_unsorted = 0;
}

xr_vector<CLocatorAPI::file*> CLocatorAPI::FileIndex::beginning_with(const std::string_view prefix)
{
    Writing writing(m_lock);
    if (m_unsorted)
        sort();

    xr_vector<file*> found;
    auto it = std::lower_bound(m_sorted.begin(), m_sorted.end(), prefix,
        [](const file* record, const std::string_view text) { return std::string_view(record->name) < text; });
    for (; it != m_sorted.end() && !std::strncmp((*it)->name, prefix.data(), prefix.size()); ++it)
    {
        if ((*it)->order)
            found.push_back(*it);
    }
    return found;
}
