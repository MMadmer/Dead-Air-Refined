// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The triangles of a level as its files hold them and as a ray meets them.
#pragma once

#include "xrCore/_vector3d.h"

#include <type_traits>

#pragma pack(push, 8)
namespace CDB
{
// What a triangle of a level says of itself.
struct Face
{
    u32 material : 14;
    u32 suppress_shadows : 1;
    u32 suppress_wm : 1;
    u32 sector : 16;
};

// Triangle
class TRI //*** 16 bytes total (was 32 :)
{
public:
    u32 verts[3]; // 3*4 = 12b
    union
    {
        u32 dummy; // 4b
        Face face;
    };

public:
    [[nodiscard]]
    auto IDvert(const size_t ID) const { return verts[ID]; }
};

static_assert(std::is_trivial_v<TRI> && std::is_standard_layout_v<TRI>);
static_assert(sizeof(TRI) == 16, "TRI always should be 16 bytes on any architecture.");

// A triangle a ray meets, as ray_visit hands it over.
struct RAY_HIT
{
    Fvector verts[3];
    u32 id;
    u32 material;
    float range;
};
// False: enough, the query ends.
using ray_visitor = bool(void* context, const RAY_HIT& hit);
// False: the ray goes through a triangle of this material.
using ray_filter = bool(const void* context, u32 material);
} // namespace CDB
#pragma pack(pop)
