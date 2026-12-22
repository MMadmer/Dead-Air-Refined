#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The filters' guide (rt_common.hlsli RtGuide): the linear view z and the view normal of every render pixel, written
// once a frame after the G-buffer is final, read by the temporal and spatial passes of the sun, the occlusion and the
// global illumination in place of the depth, position and normal targets. Vulkan only.

#include "rt_common.hlsli"
#include "da_material_codes.h"

cbuffer rt_guide_constants : register( b0 )
{
	RtView	view;
};

Texture2D<float>	gd_depth	: register( t0 );
Texture2D<float4>	gd_position	: register( t1 );
Texture2D<float4>	gd_normal	: register( t2 );

RWTexture2D<uint2>	gd_out		: register( u0 );

[numthreads( 8, 8, 1 )]
void main( uint3 id : SV_DispatchThreadID )
{
	if ( any( float2( id.xy ) >= view.size.xy ) )
		return;
	const float depth = gd_depth.Load( int3( id.xy, 0 ) );
	const float3 n = rt_is_sky( depth ) ? float3( 0.0f, 0.0f, 1.0f ) : rt_surface( gd_position, gd_normal, int2( id.xy ), view ).n_view;
	const float w = gd_position.Load( int3( id.xy, 0 ) ).w;
	const bool foliage = da_is_foliage( ( view.scene.z & RT_VIEW_GBUFFER_PACKED ) ? gbuf_unpack_mtl( w ) : abs( w ) );
	gd_out[ id.xy ] = rt_guide_pack( depth, n, foliage, view );
}
