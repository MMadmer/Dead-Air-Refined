// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The level's static geometry as the views walk it: the leaves of every sector's tree, in the order of the tree.
#pragma once

#include "LeafGroup.h"

namespace xray::render
{
class CSector;
class dxRender_Visual;

class StaticScene
{
public:
    struct Part // of a tree with an impostor
    {
        dxRender_Visual* visual;
        u32 next_test; // the frame of its next occlusion test
    };
    struct Group : LeafGroup
    {
        u64 impostors{}; // the trees with one (FLOD), which draw their parts near by
        u32 next_test{};
        u32 next_tests[Size]{};
        dxRender_Visual* visuals[Size]{};
        u32 first_part[Size]{}, part_count[Size]{}; // of one with an impostor
    };
    struct Sector
    {
        xr_vector<Group> groups;
        xr_vector<Part> parts;
    };

    // The sectors' trees are other ones now. The next frame takes them in, and no view is walked before it does.
    void outdate() { m_outdated = true; }
    // Only the tree under this root of a sector.
    void outdate(const dxRender_Visual* root) { m_changed.push_back(root); }
    void clear();
    // Once a frame, before any view is walked: which leaves are within their draw distance.
    void frame(const xr_vector<CSector*>& level);

    Sector& sector(u32 id) { return m_sectors[id]; }

private:
    void flatten(const xr_vector<CSector*>& level);

    xr_vector<Sector> m_sectors;
    xr_vector<const dxRender_Visual*> m_changed; // roots
    Fvector m_camera{};
    u32 m_frame{};
    u32 m_quality{}; // what the reaches are made for
    bool m_outdated{ true };
};
} // namespace xray::render
