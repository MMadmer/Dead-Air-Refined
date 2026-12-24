#pragma hlsl 2021
#include "da_sky_model.h"

// The sky's model as shares of its mean light, height of the sun by height of the sun (da_sky_model.h): what a picture is
// relit by keeps the picture's own brightness.

Texture3D s_sky_light;
RWTexture3D<float4> u_sky_model : register(u0);

groupshared float g_mean;

// One group a layer.
[numthreads(32, 32, 1)]
void main(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex)
{
	[branch] if (index == 0)
	{
		// The mean over the upper half of the sphere: a texel stands for the band of heights and the arc round it.
		float sum = 0.0f, weight = 0.0f;
		[loop] for (uint y = 0; y < 32; ++y)
			[loop] for (uint x = 0; x < 32; ++x)
			{
				const float2 at = float2(x, y) / 31.0f;
				const float edge = (x == 0 || x == 31 ? 0.5f : 1.0f) * (y == 31 ? 0.5f : 1.0f);
				const float w = at.y * edge / sqrt(max(1.0f - at.x * at.x, 1.0f / 31.0f));
				sum += w * dot(s_sky_light.Load(int4(x, y, id.z, 0)).rgb, float3(0.2126f, 0.7152f, 0.0722f));
				weight += w;
			}
		g_mean = sum / weight;
	}
	GroupMemoryBarrierWithGroupSync();
	u_sky_model[id] = s_sky_light.Load(int4(id, 0)) / g_mean;
}
