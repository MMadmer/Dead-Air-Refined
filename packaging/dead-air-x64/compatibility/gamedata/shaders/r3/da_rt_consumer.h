#pragma hlsl 2021
#ifndef	da_rt_consumer_h_included
#define	da_rt_consumer_h_included

// What the engine shaders read of the ray tracing passes (docs/dead-air/render-features/raytracing.md 3.5-3.9).
// da_rt: x reflections (1 water and puddles, 2 glossy surfaces too), y sun shadows, z ambient occlusion live
// this frame (0/1), w quality. It is zero on DirectX 11 and whenever an effect is off, and every consumer
// branches on it at run time: no permutation, no restart, and the frame without ray tracing is the frame it
// always was.
uniform float4		da_rt;

// The traced mirror image of glossy surfaces for combine_1's specular term: linear rgb premultiplied by a,
// the confidence (0 = the sky's cube).
Texture2D			s_rt_gloss;

// The traced global illumination (raytracing.md 3.11, 3.15): da_rt_gi.x = 1 while it ran this frame, y the share of the stock
// ambient's shortfall of sky it takes away, z the least share of the stock ambient it leaves, w the gain of its bounced
// light; s_rt_gi rgb the light that bounced off what the sun and the lamps lit (added to the stock ambient), a the share
// of the sky the rays saw (< 0: nothing traced there yet).
uniform float4		da_rt_gi;
Texture2D			s_rt_gi;

// The traced sun visibility of the render pixel (1 = lit), filtered.
Texture2D<float>	s_rt_sun;
// The mirror requests the water and puddle passes wrote: xy octahedral world direction, z view depth
// of the reflecting surface, w kind (1 puddle, 2 water).
Texture2D			s_rt_refl_req;
// The traced reflections: rgb in the frame copy's LDR space, a confidence (0 = the ray missed).
Texture2D			s_rt_refl;

// Octahedral encoding of a unit vector (the requests carry directions this way).
float2 da_rt_oct_encode( float3 n )
{
	n /= abs( n.x ) + abs( n.y ) + abs( n.z );
	float2 e = n.xy;
	[flatten] if ( n.z < 0.0f )
		e = ( 1.0f - abs( n.yx ) ) * float2( n.x >= 0.0f ? 1.0f : -1.0f, n.y >= 0.0f ? 1.0f : -1.0f );
	return e;
}

#endif	//	da_rt_consumer_h_included
