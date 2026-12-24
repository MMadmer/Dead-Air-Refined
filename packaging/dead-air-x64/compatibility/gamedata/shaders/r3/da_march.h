#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The first surface the frame shows in the way of a ray: a walk over the depth's pyramid of nearest and farthest depths
// (da_hzb_range.cs, da_hzb.cpp da_hzb_range), after FidelityFX SSSR. A cell of the pyramid the ray passes wholly in front
// of, or wholly behind by more than a surface's thickness, is left at its border; any other is entered a level lower,
// down to the pixel. So nothing on the way is stepped over, and empty screen costs a look per cell of up to 128 pixels.
//
// Along a ray on the screen 1 / z, and with it the depth a depth buffer holds, is linear: the walk stays in pixels and
// depths, and only the thickness is measured in metres.
//
// The includer defines DA_MARCH_DEPTH(p), the depth of pixel p, and DA_MARCH_RANGE(p), texel p of the pyramid.
#ifndef DA_MARCH_H
#define DA_MARCH_H

// Level k of the walk has cells of 2^k pixels a side: 0 the depth itself, the others the pyramid's (da_hzb.cpp kRangeLevels).
#define DA_MARCH_LEVELS 7

struct DaMarchFrame
{
	float2	size;	// the depth's size, pixels
	float2	inv_z;	// 1 / view z = x + y * depth
	float	hud;	// the depth the first-person slice ends at (da_first_person.h)
};

// How far a surface reaches behind what the frame shows of it, metres: a ray passing farther behind a post goes on.
float da_march_thickness(float z) { return 0.05f + 0.01f * z; }

// A ray from view depth z, coming toward the camera by dz a metre, stops short of it: behind the camera the projection flips.
float da_march_reach(float z, float dz, float reach)
{
	return dz < 0.0f ? min(reach, (min(0.2f, 0.5f * z) - z) / dz) : reach;
}

// A pixel's depth; nothing stands at the hands' pixels, whatever is behind them.
float da_march_depth(int2 p, DaMarchFrame f)
{
	const float d = DA_MARCH_DEPTH(clamp(p, 0, int2(f.size) - 1));
	return d < f.hud ? 1.0f : d;
}

// The nearest (x) and farthest (y) depth of a cell of level k > 0. The pyramid's first level is half the depth's size grown
// to whole cells of the last level; the others stand down a column to its right.
float2 da_march_range(int2 cell, int k, DaMarchFrame f)
{
	const int2 first = ((int2(f.size) + 127) >> 7) << 6;
	return DA_MARCH_RANGE(k == 1 ? cell : cell + int2(first.x, first.y - (first.y >> (k - 2))));
}

// The ray stood before pixel `last` and is behind its neighbour `next` by more than a thickness. It went through where
// the two are one surface seen at a low angle: a plane's depth is linear across the screen, so the plane of `next` and the
// pixel after it meets `last`'s depth.
bool da_march_pierced(int2 last, int2 next, float z, DaMarchFrame f)
{
	const float before = da_march_depth(last, f);
	const float plane = f.inv_z.x + f.inv_z.y * (2.0f * da_march_depth(next, f) - da_march_depth(2 * next - last, f));
	return before < 1.0f && plane > 1e-5f && abs(1.0f / plane - 1.0f / (f.inv_z.x + f.inv_z.y * before)) < da_march_thickness(z);
}

// The ray from a to b (xy pixels, z the view depth): the pixel position where it meets what the frame shows. `most` looks
// into the pyramid and the depth at most; a ray they do not suffice for met nothing.
bool da_march(float3 a, float3 b, DaMarchFrame f, uint most, out float2 at)
{
	at = 0.0f;
	const float3 p = float3(a.xy, (1.0f / a.z - f.inv_z.x) / f.inv_z.y);
	const float3 d = float3(b.xy, (1.0f / b.z - f.inv_z.x) / f.inv_z.y) - p;
	const bool2 runs = abs(d.xy) > 1e-4f;
	const float2 inv = select(runs, 1.0f / select(runs, d.xy, 1.0f), 1e30f);
	// Ahead of the ray: the side of a cell it leaves by, and a hundredth of a pixel past a border it stands on.
	const int2 side = select(d.xy >= 0.0f, 1, 0);
	const float2 nudge = select(d.xy >= 0.0f, 0.01f, -0.01f);
	// The end of the ray, of the screen or of the depth.
	const float2 leave = select(runs, (select(d.xy >= 0.0f, f.size - 0.02f, 0.02f) - p.xy) * inv, 1e30f);
	float end = min(1.0f, min(leave.x, leave.y));
	[flatten] if (d.z > 0.0f)
		end = min(end, (1.0f - p.z) / d.z);
	[branch] if (end <= 0.0f || max(abs(d.x), abs(d.y)) * end < 1.0f)
		return false;

	// From the border of the origin's own pixel.
	int2 pixel = int2(floor(p.xy + nudge));
	float2 t = select(runs, (float2(pixel + side) - p.xy) * inv, 1e30f);
	float s = min(t.x, t.y);
	pixel = int2(floor(p.xy + d.xy * s + nudge));
	int k = 2;
	bool front = true;
	[loop] for (uint i = 0u; i < most && s < end; ++i)
	{
		const int2 cell = pixel >> k;
		t = select(runs, (float2((cell + side) << k) - p.xy) * inv, 1e30f);
		const float next = min(min(t.x, t.y), end);
		// The depths the cell shows and the ray has over it. Over a pixel the ray's is the one nearest to its centre, where the
		// pixel's depth was taken: a surface seen at a low angle has another at the pixel's border.
		float2 shown, ray;
		float middle = s;
		[branch] if (k == 0)
		{
			middle = clamp(dot(float2(pixel) + 0.5f - p.xy, d.xy) / dot(d.xy, d.xy), s, next);
			shown = da_march_depth(pixel, f);
			ray = p.z + d.z * middle;
		}
		else
		{
			shown = da_march_range(cell, k, f);
			ray = p.z + d.z * float2(s, next);
		}
		const float z = 1.0f / (f.inv_z.x + f.inv_z.y * min(ray.x, ray.y));
		const bool before = max(ray.x, ray.y) <= shown.x;
		const bool behind = !before && (f.inv_z.x + f.inv_z.y * shown.y) * (z - da_march_thickness(z)) > 1.0f;
		[branch] if (k == 0 && !before && !behind)
		{
			at = p.xy + d.xy * middle;
			return true;
		}
		[branch] if (behind && front && da_march_pierced(int2(floor(p.xy + d.xy * s - nudge)), pixel, z, f))
		{
			at = p.xy + d.xy * s;
			return true;
		}
		[branch] if (before || behind)
		{
			// Past it, and a level up where the cell above was left too.
			front = before;
			s = next;
			const int2 to = int2(floor(p.xy + d.xy * s + nudge));
			[flatten] if (any((to >> (k + 1)) != (pixel >> (k + 1))))
				k = min(k + 1, DA_MARCH_LEVELS);
			pixel = to;
		}
		else
			--k;
	}
	return false;
}

#endif // DA_MARCH_H
