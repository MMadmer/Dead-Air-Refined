#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Prints in soft ground (da_prints.cpp): one group per print, its threads walking the texels round the axis of what
// pressed. The deepest wins. The depth was worked out where the ground's material and its rain are known: here is only
// the form.

#include "da_prints_common.h"

StructuredBuffer<float4> s_pr_prints : register(t8); // per print: (the axis from xy to zw), (radius, depth, wall, form)

RWTexture2D<uint> u_map : register(u0);

uniform float4 da_pr_map;   // x texels per metre, y texels per side, zw first world texel of the window
uniform float4 da_pr_stamp; // x prints, y texel (m), z the least radius the map shows (m)

// env::ground::Form
#define FORM_BOOT 1.0
#define FORM_BOWL 2.0

[numthreads(8, 8, 1)]
void main(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
	const uint i = gid.x + gid.y * 1024u;
	[branch] if (i >= uint(da_pr_stamp.x))
		return;
	const float4 axis = s_pr_prints[i * 2u];
	const float4 how = s_pr_prints[i * 2u + 1u];
	const float2 way = axis.zw - axis.xy;
	const float len = length(way);
	// What is too narrow for the map is wider in it, and as much shallower.
	const float radius = max(how.x, da_pr_stamp.z);
	const float depth = how.y * (how.x * (2.0 * len + 3.1416 * how.x)) / (radius * (2.0 * len + 3.1416 * radius));
	const float wall = max(how.z * radius, 0.5 * da_pr_stamp.y);
	const float inner = max(radius - wall, 0.0), outer = radius + 0.5 * wall;

	const int n = int(da_pr_map.y);
	const int2 w0 = int2(da_pr_map.zw);
	const int2 lo = max(int2(floor((min(axis.xy, axis.zw) - outer) * da_pr_map.x)), w0);
	const int2 hi = min(int2(floor((max(axis.xy, axis.zw) + outer) * da_pr_map.x)) + 1, w0 + n);
	[loop] for (int z = lo.y + int(tid.y); z < hi.y; z += 8)
	{
		[loop] for (int x = lo.x + int(tid.x); x < hi.x; x += 8)
		{
			const float2 p = (float2(x, z) + 0.5) * da_pr_stamp.y;
			const float t = saturate(dot(p - axis.xy, way) / max(len * len, 1e-8));
			float r = length(p - (axis.xy + way * t));
			float d = depth;
			[branch] if (how.w == FORM_BOWL)
				d *= saturate(1.0 - r * r / (radius * radius));
			else
			{
				[flatten] if (how.w == FORM_BOOT)
				{
					// The arch is narrow and carries little, the ball is the widest.
					const float a = (t - 0.42) * 7.0;
					const float arch = exp(-a * a);
					r /= (1.0 - 0.3 * arch) * lerp(0.9, 1.05, t);
					d *= 1.0 - 0.4 * arch;
				}
				d *= 1.0 - smoothstep(inner, outer, r);
			}
			[branch] if (d > 0.0005)
				InterlockedMin(u_map[da_pr_wrap(int2(x, z), n)], da_pr_word(d));
		}
	}
}
