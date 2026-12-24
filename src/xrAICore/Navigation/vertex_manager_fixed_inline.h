////////////////////////////////////////////////////////////////////////////
//  Module      : vertex_manager_fixed_inline.h
//  Created     : 21.03.2002
//  Modified    : 01.03.2004
//  Author      : Dmitriy Iassenev
//  Description : Fixed vertex manager inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#define TEMPLATE_SPECIALIZATION                           \
    template <typename TPathId, typename TIndex, u8 Mask> \
    template <typename TPathBuilder, typename TVertexAllocator, typename TCompoundVertex>

#define CFixedVertexManager \
    CVertexManagerFixed<TPathId, TIndex, Mask>::CDataStorage<TPathBuilder, TVertexAllocator, TCompoundVertex>

TEMPLATE_SPECIALIZATION
inline CFixedVertexManager::CDataStorage(const u32 vertex_count)
    : CDataStorageBase(vertex_count), CDataStorageAllocator()
{
    m_current_path_id = TPathId(0);
    m_max_node_count = vertex_count;
    const u32 slots = std::bit_ceil(std::max(2 * std::min(vertex_count, CDataStorageAllocator::Capacity), 16u));
    m_mask = slots - 1;
    m_keys = std::make_unique<u64[]>(slots);
    m_numbers = std::make_unique<u32[]>(slots);
}

TEMPLATE_SPECIALIZATION
inline u32 CFixedVertexManager::slot(const TIndex& vertex_id) const
{
    VERIFY(vertex_id < m_max_node_count);
    const u64 wanted = key(vertex_id);
    for (u32 at = home(vertex_id);; at = (at + 1) & m_mask)
    {
        const u64 found = m_keys[at];
        if (found == wanted)
            return at;
        if (found >> 32 != m_current_path_id)
            return npos;
    }
}

TEMPLATE_SPECIALIZATION
inline void CFixedVertexManager::init()
{
    CDataStorageBase::init();
    CDataStorageAllocator::init();
    ++m_current_path_id;
    if (!m_current_path_id)
    {
        std::memset(m_keys.get(), 0, (size_t(m_mask) + 1) * sizeof(u64));
        ++m_current_path_id;
    }
}

TEMPLATE_SPECIALIZATION
inline bool CFixedVertexManager::is_opened(const TCompoundVertex& vertex) const { return !!vertex.opened(); }
TEMPLATE_SPECIALIZATION
inline bool CFixedVertexManager::is_visited(const TIndex& vertex_id) const { return slot(vertex_id) != npos; }

TEMPLATE_SPECIALIZATION
inline bool CFixedVertexManager::is_closed(const TCompoundVertex& vertex) const
{
    return is_visited(vertex) && !is_opened(vertex);
}

TEMPLATE_SPECIALIZATION
inline TCompoundVertex& CFixedVertexManager::get_node(const TIndex& vertex_id) const
{
    VERIFY(is_visited(vertex_id));
    return const_cast<CDataStorage*>(this)->CDataStorageAllocator::m_vertices[m_numbers[slot(vertex_id)]];
}

TEMPLATE_SPECIALIZATION
inline TCompoundVertex* CFixedVertexManager::find_vertex(const TIndex& vertex_id) const
{
    const u32 at = slot(vertex_id);
    return at != npos ? &const_cast<CDataStorage*>(this)->CDataStorageAllocator::m_vertices[m_numbers[at]] : nullptr;
}

TEMPLATE_SPECIALIZATION
inline TCompoundVertex& CFixedVertexManager::create_vertex(TCompoundVertex& vertex, const TIndex& vertex_id)
{
    VERIFY(vertex_id < m_max_node_count);
    u32 at = home(vertex_id);
    while (m_keys[at] >> 32 == m_current_path_id && m_keys[at] != key(vertex_id))
        at = (at + 1) & m_mask;
    m_keys[at] = key(vertex_id);
    m_numbers[at] = u32(&vertex - CDataStorageAllocator::m_vertices.get());
    vertex._index = vertex_id;
    return vertex;
}

TEMPLATE_SPECIALIZATION
inline void CFixedVertexManager::add_opened(TCompoundVertex& vertex) { vertex._opened = true; }
TEMPLATE_SPECIALIZATION
inline void CFixedVertexManager::add_closed(TCompoundVertex& vertex) { vertex._opened = false; }
TEMPLATE_SPECIALIZATION
inline TPathId CFixedVertexManager::current_path_id() const { return m_current_path_id; }
#undef TEMPLATE_SPECIALIZATION
#undef CFixedVertexManager
