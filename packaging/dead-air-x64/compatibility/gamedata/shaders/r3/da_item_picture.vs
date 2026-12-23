#pragma hlsl 2021
#include "common.h"
#include "da_light_units.h"
#include "da_item_picture.h"

// A quad over the picture, and the exposure of the whole of it: the icons of the game show a black gun and a white box
// equally well, so a dark thing is lit up and a white one held back, by half of what would make them equal.

struct _in
{
	float4 P : POSITIONT;
	float2 tcJ : TEXCOORD0;
};

da_item_v2p main(_in I)
{
	static const int kSide = 16;
	const int2 size = int2(da_item_view.xy) * DA_ITEM_SAMPLES;
	float sum = 0.0f, hits = 0.0f;
	for (int y = 0; y < kSide; ++y)
	{
		for (int x = 0; x < kSide; ++x)
		{
			const int2 at = (int2(x, y) * 2 + 1) * size / (kSide * 2);
			const float hit = s_item_depth.Load(int3(at, 0)).x < 1.0f ? 1.0f : 0.0f;
			sum += dot(da_item_albedo(at), DA_LUMINANCE) * hit;
			hits += hit;
		}
	}

	da_item_v2p O;
	O.gain = hits > 0.0f ? clamp(pow(0.09f / max(sum / hits, 1e-3f), 0.5f), 0.8f, 2.4f) : 1.0f;
	O.hpos = float4(I.P.x, -I.P.y, 0.0f, 1.0f);
	return O;
}

FXVS;
