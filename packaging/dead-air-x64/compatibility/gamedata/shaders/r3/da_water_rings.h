#pragma hlsl 2021
#ifndef DA_WATER_RINGS_H
#define DA_WATER_RINGS_H

#include "shared\frame_constants.h"

// Water impact spots (env::Water::Ring), packed like the wind motors, pre-transposed:
// a pos row = (xyz, radius), a par row = (amplitude, ring-front radius, 0 ring / 1 drain,
// crater radius the ripple field dug - zero when the field never saw the ring born), info.x =
// the live count - a quiet world walks nothing. The envelopes are computed on the CPU, so
// every spot dies at zero amplitude by construction. Shared by the rain puddles (da_puddles.h)
// and open water (water.ps): a ring is a ring on any water.
#define da_wh_pos0 da_frame.da_wh_pos0
#define da_wh_pos1 da_frame.da_wh_pos1
#define da_wh_par0 da_frame.da_wh_par0
#define da_wh_par1 da_frame.da_wh_par1
static const float4 da_wh_info = da_frame.da_wh_info;

// The ripple gradient (world XZ) of every live ring at this point. A ring is a wave packet:
// the front is the LONGEST wave (the fastest, ~30 cm), behind it a train of crests that
// shorten toward the centre and die out over half a metre, and ahead of it nothing - the
// old profile let the sinusoid run past the front with a GROWING envelope (exp of a
// negative distance), which drew the front as a hard thin line. The surface window is
// tight because every emitter now places its ring ON the surface it hit. Drains are the
// puddles' own business.
//
// wfield is how much of the ripple field is under this point (1 inside its window, 0 past
// its rim). A ring the field carries is drawn here only for the rest of the window's weight -
// past the edge, where the sim absorbed it - while a ring born outside the window has no wave
// in the field at all and is drawn everywhere, window included. Without that second case a
// ring watched from the bank vanished the moment the window walked over it.
float2 da_water_rings(float3 pos_w, float wfield)
{
	float2 ripple = 0.0f;
	const int wh_count = int(da_wh_info.x);
	[loop]
	for (int ri = 0; ri < wh_count; ++ri)
	{
		const int rlo = min(ri, 3);
		const int rhi = max(ri - 4, 0);
		const float4 RP = (ri < 4) ? da_wh_pos0[rlo] : da_wh_pos1[rhi];
		const float4 RA = (ri < 4) ? da_wh_par0[rlo] : da_wh_par1[rhi];
		[branch]
		if (RP.w <= 0.0f || RA.z > 0.5f || RA.x <= 0.001f)
			continue;
		const float w = (RA.w > 0.0f) ? (1.0f - wfield) : 1.0f;
		[branch]
		if (w <= 0.001f)
			continue;
		float2 rd = pos_w.xz - RP.xz;
		const float rwd = length(rd);
		[branch]
		if (rwd > RA.y + 0.12f || rwd < 0.02f || abs(pos_w.y - RP.y) > 0.6f)
			continue;
		const float behind = RA.y - rwd;
		// Soft leading edge over the last 12 cm ahead of the front.
		const float lead = saturate(1.0f + behind * (1.0f / 0.12f));
		const float back = max(behind, 0.0f);
		// Chirp: 30 cm at the front, shorter behind (the slow short waves lag the front).
		const float k = 20.9f + 14.0f * back;
		const float wave = sin(behind * k) * exp(-back * 1.9f) * lead * RA.x;
		ripple += (rd / rwd) * (wave * 0.16f * w);
	}
	return ripple;
}

#endif // DA_WATER_RINGS_H
