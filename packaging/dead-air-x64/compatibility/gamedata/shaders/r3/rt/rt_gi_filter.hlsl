#pragma hlsl 2021
// Edge-aware a-trous filter of the accumulated global illumination (raytracing.md 3.11): a 3x3 kernel with holes, weighted by the distance to the centre's surface plane, the normals and the luminance - the latter
// loosened where the history is young (few frames: noisier) and tightened where it is long, so a settled image keeps
// its contact shading while a fresh one loses its noise. Several passes with growing steps: 1, 3 and 6 pixels of a 3x3 tent spread the light as
// far as 1, 2 and 4 of the 5x5 B3 kernel did (the sum of their variances), for 27 samples a pixel in place of 75.

#include "rt_common.hlsli"

cbuffer rt_gi_filter_constants : register( b0 )
{
	RtView	view;
	float4	filter;		// x the pass: 1, 2, 4 (steps of 1, 3, 6 pixels), y plane distance per metre of depth, z normal power, w luminance sigma
};

Texture2D<float4>	gf_source	: register( t0 );
Texture2D<float2>	gf_aux		: register( t1 );
Texture2D<float>	gf_depth	: register( t2 );
Texture2D<float4>	gf_position	: register( t3 );
Texture2D<float4>	gf_normal	: register( t4 );
Texture2D<uint2>	gf_guide	: register( t5 );	// rt_guide.hlsl, in place of the three above

RWTexture2D<float4>	gf_out		: register( u0 );

float gf_luma( float3 c ) { return dot( c, float3( 0.2126f, 0.7152f, 0.0722f ) ); }

[numthreads( 8, 8, 1 )]
void main( uint3 id : SV_DispatchThreadID )
{
	if ( any( float2( id.xy ) >= view.size.xy ) )
		return;
	const float4 centre = gf_source.Load( int3( id.xy, 0 ) );
	const RtGuide s = rt_guide( gf_guide, int2( id.xy ) );
	[branch] if ( s.sky || centre.a < 0.0f )
	{
		gf_out[ id.xy ] = centre;
		return;
	}
	const float z = s.z;
	const bool hud = s.hud;
	const float3 p = rt_view_pos( float2( id.xy ) + 0.5f, z, view );
	const float frames = gf_aux.Load( int3( id.xy, 0 ) ).x;
	const float l = gf_luma( centre.rgb );
	// The noise of a mean of n samples falls as 1/sqrt(n).
	const float sigma_l = filter.w * ( l + 0.02f ) * rsqrt( max( frames, 1.0f ) ) + 1e-4f;
	const float plane_tol = filter.y * z + 0.02f;

	static const float kTent[2] = { 0.5f, 0.25f };
	const int step = int( filter.x ) * 3 / 2;
	const int2 size = int2( view.size.xy );
	float4 sum = 0.0f;
	float weight = 0.0f;
	[unroll] for ( int y = -1; y <= 1; ++y )
	{
		[unroll] for ( int x = -1; x <= 1; ++x )
		{
			const int2 q = clamp( int2( id.xy ) + int2( x, y ) * step, int2( 0, 0 ), size - 1 );
			const float4 v = gf_source.Load( int3( q, 0 ) );
			const RtGuide sq = rt_guide( gf_guide, q );
			[branch] if ( sq.sky || v.a < 0.0f || sq.hud != hud )
				continue;
			const float zq = sq.z;
			const float3 pq = rt_view_pos( float2( q ) + 0.5f, zq, view );
			const float wp = saturate( 1.0f - abs( dot( pq - p, s.n_view ) ) / plane_tol );
			const float wn = pow( saturate( dot( sq.n_view, s.n_view ) ), filter.z );
			const float wl = exp( -abs( gf_luma( v.rgb ) - l ) / sigma_l );
			const float w = kTent[ abs( x ) ] * kTent[ abs( y ) ] * wp * wn * wl;
			sum += v * w;
			weight += w;
		}
	}
	gf_out[ id.xy ] = weight > 1e-5f ? sum / weight : centre;
}
