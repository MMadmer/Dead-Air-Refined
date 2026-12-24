// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <concepts>
#include <memory>

#include "Common/Noncopyable.hpp"
#include "xrCore/xr_types.h"
#include "xrCore/_vector3d.h"
#include "xrCore/_sphere.h"
#include "xrCore/Threading/SharedLock.hpp"

class CFrustum;
class ISpatial;

// Where the things of a world are: spheres with a mask of what they are, and the questions which of them touch a box, a
// ray or a frustum. It has no bounds, needs no preparation for a level and does not look into the things it holds.
//
// The things lie eight to a block, neighbours in space together, and over the blocks stand levels of eight boxes each, up
// to a single block: a child's place follows from its parent's, so there are no links to walk and every test takes eight
// at once. A thing that walks is written where it lies and the boxes over it grow; one that appears or jumps goes to the
// block that grows least by it. Once a frame `update` draws the grown boxes back together, and lays the things out again
// when their neighbourhoods have come apart.
//
// Any number of threads may ask at once; a change waits for them and they for it. What is found comes in the order of the
// numbers the things were registered under, so it does not depend on the layout.
class SpatialIndex : private Noncopyable
{
public:
    // The list a query fills: any that can be sized and then written in place. What was in it goes.
    class Found
    {
        void* m_list;
        ISpatial** (*m_sized)(void* list, u32 count);

    public:
        template <typename List>
            requires(!std::same_as<List, Found>)
        Found(List& list)
            : m_list(&list), m_sized([](void* const of, const u32 count) -> ISpatial** {
                  List& filled = *static_cast<List*>(of);
                  filled.resize(count);
                  return filled.data();
              })
        {
        }
        ISpatial** sized(const u32 count) const { return m_sized(m_list, count); }
    };
    using Item = u32; // the number of a registered thing
    static constexpr Item None = ~0u;

    explicit SpatialIndex(pcstr name);
    ~SpatialIndex();

    // A thing whose sphere is not finite is registered and is nowhere until a move brings it to a place. `type` is of the
    // lower 31 bits.
    Item insert(ISpatial* owner, const Fsphere& sphere, u32 type);
    // False when the sphere is not finite: the thing stays where it was.
    bool move(Item item, const Fsphere& sphere);
    void retype(Item item, u32 type);
    void remove(Item item);
    // Once a frame.
    void update();

    // The sphere the thing is found by. False when it is nowhere.
    bool place_of(Item item, Fsphere& sphere) const;

    // Things with any of the bits; ~0 stands for every thing.
    void q_box(Found found, u32 any_of, const Fvector& center, const Fvector& half_size) const;
    // The cube around the sphere.
    void q_sphere(Found found, u32 any_of, const Fvector& center, float radius) const;
    void q_frustum(Found found, u32 any_of, const CFrustum& frustum) const;
    // Things with all of the bits, up to `range` along the unit vector `dir`.
    void q_ray(Found found, u32 all_of, const Fvector& start, const Fvector& dir, float range) const;

    struct Met
    {
        ISpatial* thing;
        float at; // where the ray comes into its sphere, 0 when it begins there
        Item item;
    };
    // The same things in the order the ray comes to them. Of those it comes to at once the first registered is the first.
    void q_ray(xr_vector<Met>& met, u32 all_of, const Fvector& start, const Fvector& dir, float range) const;

    struct Counts
    {
        u32 things; // that have a place
        u32 blocks;
        u32 layouts; // made since the start
    };
    Counts counts() const;
    // Every thing is where it is said to be and under boxes that hold it.
    bool consistent() const;

    pcstr name() const { return m_name; }

private:
    struct Tree;
    struct Workspace;
    // What lives alike lies in a tree of its own.
    enum Kind : u8
    {
        Lights, // and none of them walks
        Large, // would stretch the boxes of what lies around
        Lively, // walk, fly, appear and vanish
        Still,
        Kinds
    };

    struct Entry
    {
        ISpatial* owner;
        u32 slot; // None: nowhere
        u32 type;
        Kind kind;
    };

    static Kind kind_of(float radius, u32 type);
    void place(Item item, const Fsphere& sphere);
    void displace(Item item);
    void lay_out(Kind kind);
    // Under the lock: `take` is given every block of things below the boxes the query touches, and what is left to test there.
    template <typename Query, typename Take>
    void visit(const Query& query, Take&& take) const;
    template <typename Query>
    void walk(Found found, const Query& query) const;

    mutable SharedLock m_lock;
    std::unique_ptr<Tree[]> m_trees;
    std::unique_ptr<Workspace> m_workspace; // of `update`
    xr_vector<Entry> m_entries;
    xr_vector<Item> m_free;
    u32 m_layouts{};
    string64 m_name;
};
