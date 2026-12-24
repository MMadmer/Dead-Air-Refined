#pragma hlsl 2021
#ifndef DA_WIND_AIR_H
#define DA_WIND_AIR_H

// The air that the local sources of wind - blasts, anomalies, rotors, fans - move round the camera, for whatever flies in
// it: a volume a compute pass fills anew every frame (da_wind_local.cs, src/Layers/Vulkan/Render/da_wind_local.cpp),
// cells of a metre, two in height, up to 59 m to the side and 27 m up and down. The texel of a place is the place itself,
// wrapped. The weather's own wind is not in it. The caller's pass names s_wind_air and smp_linear.
Texture3D<float4> s_wind_air;
uniform float4 da_wind_air;	// xyz: the middle of the volume, w: 1 while any of it moves

// Metres a second.
float3 da_wind_air_at(float3 pos_w)
{
	const float3 d = abs(pos_w - da_wind_air.xyz);
	const float inside = saturate((59.0f - max(d.x, d.z)) * (1.0f / 10.0f)) * saturate((27.0f - d.y) * (1.0f / 5.0f));
	[branch] if (da_wind_air.w < 0.5f || inside <= 0.0f)
		return float3(0.0f, 0.0f, 0.0f);
	return s_wind_air.SampleLevel(smp_linear, pos_w * float3(1.0f / 128.0f, 1.0f / 64.0f, 1.0f / 128.0f), 0.0f).xyz * inside;
}

// The place that air is at after so many seconds of going where it is moved, or was at before them (less than 0).
float3 da_wind_air_walk(float3 pos_w, float seconds, uint steps)
{
	[loop] for (uint i = 0u; i < steps; ++i)
		pos_w += da_wind_air_at(pos_w) * (seconds / float(steps));
	return pos_w;
}

#endif // DA_WIND_AIR_H
