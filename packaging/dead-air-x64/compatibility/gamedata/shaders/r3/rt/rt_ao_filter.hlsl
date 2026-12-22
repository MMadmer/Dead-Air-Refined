#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The guided filter of the traced occlusion (gtao.h gtao_filter_pixel, s_gtao element 1) as one compute pass: the same
// 8x8 window of (view z, occlusion) pairs and the same sums, with every 2x2 quad's moments computed once for the group
// instead of gathered by each of the sixteen pixels that sum it. Vulkan only.
//
// A pixel's window is the sixteen quads whose top-left texels lie at the pixel plus -4, -2, 0 and 2 on each axis; the
// quads of an 8x8 group start within a 14x14 square, their texels within 15x15. A quad's moments are formed from its
// four texels in the order the gather returns them, (x, y + 1), (x + 1, y + 1), (x + 1, y), (x, y), and summed in the
// pixel shader's order of offsets: every float operation of a pixel is the shader's, on the same values. The texels
// outside the target are its edge (the pixel shader's sampler clamps).

#include "rt_common.hlsli"

cbuffer rt_ao_filter_constants : register( b0 )
{
	RtView	view;
};

Texture2D<float2>			af_source	: register( t0 );	// x view z, y occlusion (rt_ao_temporal.hlsl at_ao)
RWTexture2D<float>			af_out		: register( u0 );

#define AF_TEXELS 15
#define AF_QUADS 14
groupshared float	af_z[ AF_TEXELS * AF_TEXELS ];
groupshared float	af_o[ AF_TEXELS * AF_TEXELS ];
groupshared float4	af_moments[ AF_QUADS * AF_QUADS ];

[numthreads( 8, 8, 1 )]
void main( uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID, uint gi : SV_GroupIndex )
{
	const int2 last = int2( view.size.xy ) - 1;
	const int2 origin = int2( gid.xy ) * 8 - 4;
	[loop] for ( uint i = gi; i < AF_TEXELS * AF_TEXELS; i += 64u )
	{
		const int2 p = clamp( origin + int2( i % AF_TEXELS, i / AF_TEXELS ), int2( 0, 0 ), last );
		const float2 v = af_source.Load( int3( p, 0 ) );
		af_z[ i ] = v.x;
		af_o[ i ] = v.y;
	}
	GroupMemoryBarrierWithGroupSync();
	[loop] for ( uint q = gi; q < AF_QUADS * AF_QUADS; q += 64u )
	{
		const uint k = ( q / AF_QUADS ) * AF_TEXELS + q % AF_QUADS;
		const float4 depth_tap = float4( af_z[ k + AF_TEXELS ], af_z[ k + AF_TEXELS + 1u ], af_z[ k + 1u ], af_z[ k ] );
		const float4 occ_tap = float4( af_o[ k + AF_TEXELS ], af_o[ k + AF_TEXELS + 1u ], af_o[ k + 1u ], af_o[ k ] );
		precise float4 m = float4(
			dot( depth_tap, ( 1.0 ).xxxx ),
			dot( depth_tap, depth_tap ),
			dot( occ_tap, ( 1.0 ).xxxx ),
			dot( occ_tap, depth_tap ) );
		af_moments[ q ] = m;
	}
	GroupMemoryBarrierWithGroupSync();
	if ( any( float2( id.xy ) >= view.size.xy ) )
		return;

	// The pixel shader's offsets in its order, as the quads' places in the group's 14x14 square (offset + 4).
	static const uint2 kQuad[16] =
	{
		uint2( 4, 4 ), uint2( 4, 6 ), uint2( 6, 6 ), uint2( 6, 4 ), uint2( 2, 2 ), uint2( 4, 2 ), uint2( 2, 4 ), uint2( 0, 0 ),
		uint2( 2, 0 ), uint2( 4, 0 ), uint2( 6, 0 ), uint2( 0, 2 ), uint2( 0, 4 ), uint2( 6, 2 ), uint2( 0, 6 ), uint2( 2, 6 )
	};
	precise float4 x_x2_y_xy = ( 0.0 ).xxxx;
	[unroll] for ( int j = 0; j < 16; j++ )
	{
		const uint2 c = gtid.xy + kQuad[ j ];
		x_x2_y_xy += af_moments[ c.y * AF_QUADS + c.x ];
	}
	x_x2_y_xy *= 0.015625;
	const float center_tap = af_z[ ( gtid.y + 4u ) * AF_TEXELS + gtid.x + 4u ];
	precise float cyx = ( x_x2_y_xy.w - x_x2_y_xy.x * x_x2_y_xy.z );
	precise float vx = ( x_x2_y_xy.y - x_x2_y_xy.x * x_x2_y_xy.x ) + 1e-4;
	precise float beta = cyx * rcp( vx );
	precise float alpha = x_x2_y_xy.z - beta * x_x2_y_xy.x;
	precise float r = saturate( beta * center_tap + alpha );
	af_out[ id.xy ] = r;
}
