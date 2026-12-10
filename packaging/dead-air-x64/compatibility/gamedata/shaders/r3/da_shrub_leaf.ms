// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Shrubs and trees, the leaves that stand as a triangle each (the far leaves, a spray's own past d0) as mesh groups:
// SHRUB_LEAF_GROUP leaves a group, a thread a leaf. The vertex draw worked a leaf out three times, once a corner; here
// its three corners come from one thread (da_shrub_leaf_vs.h). The lists and the chunks are the vertex draw's: leaf
// `leaf` of the draw is leaf j of element `local` of instance `iid`.

#define SHRUB_LEAF_MESH
#define SHRUB_LEAF_CORNERS	3
#include "da_shrub_leaf_vs.h"

[outputtopology("triangle")]
[numthreads(SHRUB_LEAF_GROUP, 1, 1)]
void	main	(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID,
	out vertices v2p_shrub_leaf verts[3 * SHRUB_LEAF_GROUP], out indices uint3 tris[SHRUB_LEAF_GROUP])
{
	SetMeshOutputCounts(3u * SHRUB_LEAF_GROUP, SHRUB_LEAF_GROUP);
	const uint per = uint(da_shrub_draw.x), lpe = per / 3u;
	const uint leaf = gid.x * SHRUB_LEAF_GROUP + tid.x;
	const uint slot = leaf / lpe, j = leaf - slot * lpe;
	const uint iid = slot / SHRUB_CHUNK, local = slot - iid * SHRUB_CHUNK;
	const uint v0 = 3u * tid.x;
	v2p_shrub_leaf O[SHRUB_LEAF_CORNERS];
	shrub_leaf_vertices(shrub_vertex(local * per + j * 3u, iid, SHRUB_K_LEAF), O);
	verts[v0] = O[0];
	verts[v0 + 1u] = O[1];
	verts[v0 + 2u] = O[2];
	tris[tid.x] = uint3(v0, v0 + 1u, v0 + 2u);
}
