// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/_vector3d.h"

#include "TreeWalk.h"

#include <xmmintrin.h>

namespace CDB
{
class TRI;

// As the kernels of TreeWalk.h have the triangles.
inline const u32 (*numbers_of(const TRI* tris))[4] { return reinterpret_cast<const u32 (*)[4]>(tris); }

// The corners of the triangles a query looks at next: they lie far apart.
ICF void fetch_corners(const Fvector* verts, const TRI* tris, const u32* numbers, u32 count)
{
    const auto corners = numbers_of(tris);
    for (u32 i = 1; i < count; ++i)
        for (int corner = 0; corner < 3; ++corner)
            _mm_prefetch(reinterpret_cast<const char*>(verts + corners[numbers[i]][corner]), _MM_HINT_T0);
}

class Tree
{
    xr_vector<Node> m_nodes;

public:
    // At least two triangles. The tree, and with it the order of the answers, does not depend on the threads that make it.
    void build(const Fvector* verts, const TRI* tris, u32 count);
    void clear() { m_nodes = {}; }

    // Null: there are no triangles.
    [[nodiscard]]
    const Node* root() const { return m_nodes.empty() ? nullptr : m_nodes.data(); }
};
} // namespace CDB
