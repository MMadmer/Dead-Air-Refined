#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

//	phase_save_picture (r4_rendertarget_phase_save_picture.cpp): the finished frame as the picture of a save. A texel is
//	the mean of what it covers of the frame; a pixel two texels share counts for either by its share.

// kPicture of the phase.
#define DA_SAVE_PICTURE	128u

Texture2D s_save_frame : register(t0);
RWTexture2D<unorm float4> u_picture : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 texel : SV_DispatchThreadID)
{
	uint2 size;
	s_save_frame.GetDimensions(size.x, size.y);

	// In units both grids divide into: a pixel of the frame is DA_SAVE_PICTURE of them, a texel the frame's size.
	const uint2 begin = texel.xy * size;
	const uint2 end = begin + size;

	float4 sum = 0.0f;
	for (uint y = begin.y / DA_SAVE_PICTURE; y * DA_SAVE_PICTURE < end.y; ++y)
	{
		float4 row = 0.0f;
		for (uint x = begin.x / DA_SAVE_PICTURE; x * DA_SAVE_PICTURE < end.x; ++x)
		{
			const uint overlap = min(end.x, (x + 1u) * DA_SAVE_PICTURE) - max(begin.x, x * DA_SAVE_PICTURE);
			row += s_save_frame.Load(int3(x, y, 0)) * float(overlap);
		}
		const uint overlap = min(end.y, (y + 1u) * DA_SAVE_PICTURE) - max(begin.y, y * DA_SAVE_PICTURE);
		sum += row * float(overlap);
	}
	u_picture[texel.xy] = sum / (float(size.x) * float(size.y));
}
