// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// SpeedTree models (docs/dead-air/TREES.md, "SpeedTree models"; tools/trees/FORMAT.md, "SpeedTree model .st9"): the
// reader of the SpeedTree Modeler's game export. The model comes out in metres in the engine's space, per level of
// detail its wood and of the finest one its foliage as triangle lists, the foliage's vertices grouped by leaf, then the bones, the
// collision objects and the crown's measures. No engine types, so a standalone test builds it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace da_st9
{
struct V3
{
    float x{}, y{}, z{};
};

struct Vertex
{
    V3 pos;      // (anchor + offset) * unit
    V3 next;     // (anchor + the next level's offset) * unit
    V3 anchor;   // where a leaf hangs (a wood vertex: its anchor as the file has it)
    V3 normal, tangent;
    bool mirrored{}; // the binormal is cross(normal, tangent), not cross(tangent, normal)
    float u{}, v{};
    float ao{};      // the ambient occlusion, 0 dark .. 1 open
    uint32_t bone{}; // the id of the bone it follows (0: none)
    // The limb it sways with (read_limbs; a leaf's every vertex its anchor's): 0 on the trunk .. 1 at the limb's far end
    // (the path along the bones from where the limb leaves the trunk over the limb's longest, squared), the limb's
    // length (m), its phase and its sway axis (horizontal, across the limb's first bone).
    float limb_w{}, limb_len{};
    uint32_t limb_phase{};
    V3 limb_axis{1.f, 0.f, 0.f};
    // A wood vertex's bone: its radius (m) and its order off the trunk (0 the trunk, 1 a limb's first bone, 2 the bones
    // off it, ...).
    float radius{};
    uint32_t level{};
};

// One leaf: the foliage vertices that share an anchor.
struct Leaf
{
    V3 anchor;
    uint32_t first{}, count{};
    float ao{};      // its vertices' mean ambient occlusion
    uint32_t fnv{};  // FNV-1a (32 bit) over the anchor's twelve bytes as the file stores them
};

struct Lod
{
    std::vector<Vertex> wood_v, leaf_v;      // the leaf vertices leaf by leaf
    std::vector<uint32_t> wood_i, leaf_i;    // triangle lists into wood_v and leaf_v
    std::vector<Leaf> leaves;
};

struct Bone
{
    uint32_t id{}, parent{};
    V3 start, end;
    float radius{};
};

// A capsule between a and b (a sphere where they are one).
struct Collision
{
    V3 a, b;
    float radius{};
};

struct Model
{
    uint32_t major{}, minor{};
    float unit{}; // the scene unit in metres
    std::vector<Lod> lods; // the finest first; it alone has the foliage (a coarser level wears some of its leaves)
    std::vector<Bone> bones;
    std::vector<Collision> collision;
    V3 lo, hi;              // the extents
    float crown_base{};     // the lowest leaf anchor's height (level 0)
    float crown_width{};    // the foliage's larger horizontal span (level 0)
};

// Parses a .st9 file's bytes; false (why: the reason) for one FORMAT.md refuses.
bool read(const void* data, size_t size, Model& out, std::string* why = nullptr);
} // namespace da_st9
