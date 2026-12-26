#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The draws of the ribbons of particles that live on the video card: how many quads each of them has.
#include "da_effect_strands.h"

struct Piece
{
	uint draw;
	uint before;	// quads of its renderer in the pieces before it
	uint vertex;
	uint most;		// quads
};

ByteAddressBuffer pieces : register(t0);
ByteAddressBuffer papers : register(t1);
ByteAddressBuffer sums : register(t2);
ByteAddressBuffer seen : register(t3);
RWByteAddressBuffer args : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= strand_first)
		return;
	const Piece piece = pieces.Load<Piece>(id.x * 16);
	const uint2 range = sums.Load2(range_at(piece.draw));
	const uint all = seen.Load(strands_of(papers, piece.draw).counter * 4) ? range.y - range.x : 0;
	const uint quads = min(all - min(all, piece.before), piece.most);
	// Indices, instances, the first index, the first vertex, the first instance.
	args.Store4(id.x * 20, uint4(quads * 6, 1, 0, piece.vertex));
	args.Store(id.x * 20 + 16, 0);
}
