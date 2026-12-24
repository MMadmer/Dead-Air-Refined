#pragma hlsl 2021
#ifndef DA_WIND_LOCAL_H
#define DA_WIND_LOCAL_H

// How the local sources of wind - blasts, anomalies, rotors, fans - lean the plants round the camera: two volumes of
// springs kept on the GPU (da_wind_local.cs, src/Layers/Vulkan/Render/da_wind_local.cpp), cells of half a metre up to
// 28 m and of two metres up to 118 m, two metres and four in height. A texel's xy: the horizontal lean (world XZ) per
// unit of a plant's height. The texel of a place is the place itself, wrapped. The slots are the last a stage has:
// buffers are bound to the first by number.
Texture3D<float4> s_wind_local0 : register(t12);
Texture3D<float4> s_wind_local1 : register(t13);
Texture3D<float4> s_wind_local0_prev : register(t14);
Texture3D<float4> s_wind_local1_prev : register(t15);
// xyz: the middle of the volumes, w: 1 while they hold anything; the second as the previous frame drew with them.
uniform float4 da_wind_local;
uniform float4 da_wind_local_prev;

bool da_wind_local_on(bool prev) { return (prev ? da_wind_local_prev.w : da_wind_local.w) > 0.5f; }

float2 da_wind_local_lean(float3 pos_w, bool prev)
{
	const float4 mid = prev ? da_wind_local_prev : da_wind_local;
	[branch] if (mid.w < 0.5f)
		return float2(0.0f, 0.0f);
	const float3 d = abs(pos_w - mid.xyz);
	const float side = max(d.x, d.z);
	const float outer = saturate((118.0f - side) * (1.0f / 12.0f)) * saturate((22.0f - d.y) * (1.0f / 5.0f));
	[branch] if (outer <= 0.0f)
		return float2(0.0f, 0.0f);
	const float inner = saturate((28.5f - side) * (1.0f / 4.0f)) * saturate((11.0f - d.y) * (1.0f / 2.0f));
	float2 lean = float2(0.0f, 0.0f);
	[branch] if (inner < 1.0f)
	{
		const float3 uvw = pos_w * float3(1.0f / 256.0f, 1.0f / 64.0f, 1.0f / 256.0f);
		lean = (prev ? s_wind_local1_prev.SampleLevel(smp_linear, uvw, 0.0f).xy : s_wind_local1.SampleLevel(smp_linear, uvw, 0.0f).xy) * outer;
	}
	[branch] if (inner > 0.0f)
	{
		const float3 uvw = pos_w * float3(1.0f / 64.0f, 1.0f / 32.0f, 1.0f / 64.0f);
		const float2 near = prev ? s_wind_local0_prev.SampleLevel(smp_linear, uvw, 0.0f).xy : s_wind_local0.SampleLevel(smp_linear, uvw, 0.0f).xy;
		lean = lerp(lean, near, inner);
	}
	return lean;
}

#endif // DA_WIND_LOCAL_H
