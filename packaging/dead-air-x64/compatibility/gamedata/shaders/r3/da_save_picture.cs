#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

//	phase_save_picture (r4_rendertarget_phase_save_picture.cpp): the middle of the finished frame, 16 to 9 on any screen,
//	as the picture of a save. A texel is the mean of what it covers of the frame; a pixel two texels share counts for
//	either by its share.

// kPictureWidth and kPictureHeight of the phase.
static const uint2 DA_SAVE_PICTURE = uint2(1280u, 720u);

Texture2D s_save_frame : register(t0);
RWTexture2D<unorm float4> u_picture : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 texel : SV_DispatchThreadID)
{
	uint2 size;
	s_save_frame.GetDimensions(size.x, size.y);
	const uint2 part = min(size, max(size.yx * DA_SAVE_PICTURE / DA_SAVE_PICTURE.yx, 1u));
	const uint2 corner = (size - part) / 2u;

	// In units both grids divide into: a pixel of the frame is DA_SAVE_PICTURE of them, a texel the part's size.
	const uint2 begin = texel.xy * part;
	const uint2 end = begin + part;

	float4 sum = 0.0f;
	for (uint y = begin.y / DA_SAVE_PICTURE.y; y * DA_SAVE_PICTURE.y < end.y; ++y)
	{
		float4 row = 0.0f;
		for (uint x = begin.x / DA_SAVE_PICTURE.x; x * DA_SAVE_PICTURE.x < end.x; ++x)
		{
			const uint overlap = min(end.x, (x + 1u) * DA_SAVE_PICTURE.x) - max(begin.x, x * DA_SAVE_PICTURE.x);
			row += s_save_frame.Load(int3(corner + uint2(x, y), 0)) * float(overlap);
		}
		const uint overlap = min(end.y, (y + 1u) * DA_SAVE_PICTURE.y) - max(begin.y, y * DA_SAVE_PICTURE.y);
		sum += row * float(overlap);
	}
	u_picture[texel.xy] = sum / (float(part.x) * float(part.y));
}
