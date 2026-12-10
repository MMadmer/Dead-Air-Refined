// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Trees, the arguments of the GPU cut's draws (da_tree_cut.cs): a group a draw turns the words its list took into
// DrawIndexedInstanced arguments - 64 elements an instance, the vertex class's indices - and marks the rest of its last
// instance as the list's tail (all ones: shrub_vertex draws nothing there).

#include "common.h"
#include "da_shrub_common.h"

RWByteAddressBuffer	da_tree_cut_chunks	: register(u0);	// the chunk buffer, the lists past SHRUB_CUT_WORDS
RWByteAddressBuffer	da_tree_cut_counts	: register(u1);
RWByteAddressBuffer	da_tree_cut_args	: register(u2);	// 20 bytes a draw, then the mesh and the spill arguments

uniform float4	da_tree_cut_reg[SHRUB_DRAWS];	// x its list's first word, y its room (whole instances), z indices an
												// instance, w the class's first index
uniform float4	da_tree_cut1;					// x the phase's first count and arguments (draws), y the mesh arguments' first byte (0 none), z the spill arguments'
uniform float4	da_tree_cut_mesh[(SHRUB_DRAWS + 3) / 4];	// a draw's mesh groups an instance (0: no mesh draw of it)

[numthreads(SHRUB_CHUNK, 1, 1)]
void	main	(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
	const uint d = gid.x, at = uint(da_tree_cut1.x) + d;
	const float4 reg = da_tree_cut_reg[d];
	const uint n = min(da_tree_cut_counts.Load(at * 4u), uint(reg.y));
	const uint inst = (n + SHRUB_CHUNK - 1u) / SHRUB_CHUNK;
	if (n + tid.x < inst * SHRUB_CHUNK)
		da_tree_cut_chunks.Store(SHRUB_CUT_WORDS + (uint(reg.x) + n + tid.x) * 4u, 0xFFFFFFFFu);
	if (tid.x == 0u)
	{
		da_tree_cut_args.Store4(at * 20u, uint4(uint(reg.z), inst, uint(reg.w), 0u));
		da_tree_cut_args.Store(at * 20u + 16u, 0u);
#ifdef GRIZZLY_VULKAN
		// The same list as mesh groups (da_shrub_leaf.ms: the draws whose elements stand as triangles, a leaf each). One
		// record holds 65535 groups: a list past them goes to the vertex draw of the spill arguments, which every other
		// list leaves empty.
		[branch] if (da_tree_cut1.y > 0.5f)
		{
			const uint groups = inst * uint(da_tree_cut_mesh[d >> 2u][d & 3u]);
			const bool fits = groups <= 65535u;
			da_tree_cut_args.Store3(uint(da_tree_cut1.y) + at * 12u, uint3(fits ? groups : 0u, 1u, 1u));
			da_tree_cut_args.Store4(uint(da_tree_cut1.z) + at * 20u, uint4(uint(reg.z), fits ? 0u : inst, uint(reg.w), 0u));
			da_tree_cut_args.Store(uint(da_tree_cut1.z) + at * 20u + 16u, 0u);
		}
#endif
	}
}
