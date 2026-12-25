////////////////////////////////////////////////////////////////////////////
//	Module 		: quadtree.h
//	Created 	: 23.03.2004
//  Modified 	: 23.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Quadtree class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrEngine/Feel_Touch.h"

template <typename _object_type>
class CQuadTree
{
public:
    struct CQuadNode
    {
        CQuadNode* m_neighbours[4];

        IC CQuadNode*& next() { return (m_neighbours[0]); }
    };

    struct CListItem
    {
        _object_type* m_object;
        CListItem* m_next;

        IC CListItem*& next() { return (m_next); }
    };

    // Objects in blocks that never move; what was given back is used again first.
    template <typename T>
    struct CStorage
    {
        static constexpr size_t BlockSize = 16 * 1024 / sizeof(T);

        T* m_free{};
        size_t m_used{ BlockSize }; // of the last block
        xr_vector<std::unique_ptr<T[]>> m_blocks;

        T* get_object()
        {
            if (T* node = m_free)
            {
                m_free = node->next();
                *node = {};
                return node;
            }
            if (m_used == BlockSize)
            {
                m_blocks.push_back(std::make_unique<T[]>(BlockSize));
                m_used = 0;
            }
            return &m_blocks.back()[m_used++];
        }

        void clear()
        {
            m_blocks.clear();
            m_free = nullptr;
            m_used = BlockSize;
        }

        void remove(T*& node)
        {
            node->next() = m_free;
            m_free = node;
            node = 0;
        }
    };

    using CQuadNodeStorage = CStorage<CQuadNode>;
    using CListItemStorage = CStorage<CListItem>;

protected:
    Fvector m_center;
    float m_radius;
    int m_max_depth;
    CQuadNode* m_root;
    CQuadNodeStorage m_nodes;
    CListItemStorage m_list_items;
    size_t m_leaf_count;

protected:
    IC u32 neighbour_index(const Fvector& position, Fvector& center, float distance) const;
    IC void nearest(const Fvector& position, float radius, xr_vector<_object_type*>& objects, CQuadNode* node,
        Fvector center, float distance, int depth) const;
    IC _object_type* remove(const _object_type* object, CQuadNode*& node, Fvector center, float distance, int depth);
    IC void all(xr_vector<_object_type*>& objects, CQuadNode* node, int depth) const;

public:
    IC CQuadTree(const Fbox& box, float min_cell_size);
    IC void clear();
    IC void insert(_object_type* object);
    IC _object_type* remove(const _object_type* object);
    IC _object_type* find(const Fvector& position) const;
    IC void nearest(const Fvector& position, float radius, xr_vector<_object_type*>& objects, bool clear = true) const;
    IC void all(xr_vector<_object_type*>& objects, bool clear = true) const;
    IC size_t size() const;
    IC bool empty() const;
};

#include "quadtree_inline.h"
