////////////////////////////////////////////////////////////////////////////
//  Module      : vertex_manager_fixed.h
//  Created     : 21.03.2002
//  Modified    : 01.03.2004
//  Author      : Dmitriy Iassenev
//  Description : Fixed vertex manager
////////////////////////////////////////////////////////////////////////////

#pragma once

template <typename TPathId, typename TIndex, u8 Mask>
struct CVertexManagerFixed
{
    template <typename TCompoundVertex>
    struct VertexData
    {
        using Index = TIndex;
        Index _index;
        bool _opened;

        Index index() const { return _index; }
        Index opened() const { return _opened; }
    };

    template <typename TPathBuilder, typename TVertexAllocator, typename TCompoundVertex>
    class CDataStorage : public TPathBuilder::template CDataStorage<TCompoundVertex>,
                         public TVertexAllocator::template CDataStorage<TCompoundVertex>
    {
    public:
        using CDataStorageBase = typename TPathBuilder::template CDataStorage<TCompoundVertex>;
        using CDataStorageAllocator = typename TVertexAllocator::template CDataStorage<TCompoundVertex>;

    protected:
        static_assert(sizeof(TPathId) == 4 && sizeof(TIndex) == 4);

        TPathId m_current_path_id;
        u32 m_max_node_count;
        // The vertices this search has visited, an open-addressed table of twice as many slots as the allocator has
        // vertices: a search visits a few thousand nodes of a level's million, and a table of them all was ten times the
        // size of the processor's second cache. A slot of an older search is an empty one, so nothing is ever cleared.
        // Eight nodes in a row share a cache line, as their numbers go along the level's rows.
        u32 m_mask;
        std::unique_ptr<u64[]> m_keys; // the search's number over the node's
        std::unique_ptr<u32[]> m_numbers; // the vertex's place in the allocator's store

        static constexpr u32 npos = u32(-1);
        inline u64 key(const TIndex& vertex_id) const { return u64(m_current_path_id) << 32 | vertex_id; }
        inline u32 home(const TIndex& vertex_id) const
        {
            return ((((vertex_id >> 3) * 2654435761u) >> 12) << 3 | (vertex_id & 7)) & m_mask;
        }
        inline u32 slot(const TIndex& vertex_id) const; // npos: not visited

    public:
        inline CDataStorage(const u32 vertex_count);
        inline void init();
        inline bool is_opened(const TCompoundVertex& vertex) const;
        inline bool is_visited(const TIndex& vertex_id) const;
        inline bool is_closed(const TCompoundVertex& vertex) const;
        inline TCompoundVertex& get_node(const TIndex& vertex_id) const;
        // is_visited() immediately followed by get_node() was two lookups of the same
        // index on the hottest path of every search; this answers both at once.
        inline TCompoundVertex* find_vertex(const TIndex& vertex_id) const;
        inline TCompoundVertex& create_vertex(TCompoundVertex& vertex, const TIndex& vertex_id);
        inline void add_opened(TCompoundVertex& vertex);
        inline void add_closed(TCompoundVertex& vertex);
        inline TPathId current_path_id() const;
    };
};

#include "vertex_manager_fixed_inline.h"
