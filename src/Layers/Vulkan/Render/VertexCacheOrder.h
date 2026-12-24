// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xr_types.h"
#include "xrCommon/xr_vector.h"

#include <span>

namespace xray::render
{
// How many vertices a card shades for these triangles when it keeps the last `cache` of them.
u32 vertex_cache_misses(std::span<const u16> indices, u32 cache);

// Orders the triangles so that a vertex comes again while such a cache still has it, and numbers the vertices as they are
// first drawn. The result is the former number of every vertex; those no triangle has stand last. (P. V. Sander, D. Nehab
// and J. Barczak, "Fast Triangle Reordering for Vertex Locality and Reduced Overdraw", 2007: the triangles round one
// vertex after another, in a time that grows with their number.)
xr_vector<u32> vertex_cache_order(std::span<u16> indices, u32 vertex_count, u32 cache);
} // namespace xray::render
