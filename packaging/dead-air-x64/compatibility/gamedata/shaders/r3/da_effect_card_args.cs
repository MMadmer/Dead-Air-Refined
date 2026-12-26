#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The draws of particles that live on the video card: how many quads each of them has (EffectCard.cpp).

struct Piece
{
	uint counter;
	uint before;	// quads of its drawing in the pieces before it
	uint vertex;
	uint most;	// quads
};

ByteAddressBuffer pieces : register(t0);
ByteAddressBuffer seen : register(t1);
RWByteAddressBuffer args : register(u0);

cbuffer effect_card : register(b0)
{
	uint pieces_count;
};

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= pieces_count)
		return;
	const Piece piece = pieces.Load<Piece>(id.x * 16);
	const uint all = seen.Load(piece.counter * 4);
	const uint quads = min(all - min(all, piece.before), piece.most);
	// Indices, instances, the first index, the first vertex, the first instance.
	args.Store4(id.x * 20, uint4(quads * 6, 1, 0, piece.vertex));
	args.Store(id.x * 20 + 16, 0);
}
