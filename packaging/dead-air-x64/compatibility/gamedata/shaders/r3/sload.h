#ifndef SLOAD_H
#define SLOAD_H

#include "common.h"

#define GLOSS_MUL 2//.1f

#ifdef	MSAA_ALPHATEST_DX10_1
#if MSAA_SAMPLES == 2
static const float2 MSAAOffsets[2] = { float2(4,4), float2(-4,-4) };
#endif
#if MSAA_SAMPLES == 4
static const float2 MSAAOffsets[4] = { float2(-2,-6), float2(6,-2), float2(-6,2), float2(2,6) };
#endif
#if MSAA_SAMPLES == 8
static const float2 MSAAOffsets[8] = { float2(1,-3), float2(-1,3), float2(5,1), float2(-3,-5),
								               float2(-5,5), float2(-7,-1), float2(3,7), float2(7,-7) };
#endif
#endif	//	MSAA_ALPHATEST_DX10_1

//////////////////////////////////////////////////////////////////////////////////////////
// Bumped surface loader                //
//////////////////////////////////////////////////////////////////////////////////////////
struct	surface_bumped
{
	float4	base;
	float3	normal;
	float	gloss;
	float	height;

};

// Steep parallax knobs (r__parallax_*): x = full-strength distance (m), y = end distance,
// z = depth, w = self-shadow strength.
uniform float4 da_parallax;
// x = max search steps, y = min steps, z = sun-ray steps, w = debug mode.
uniform float4 da_parallax2;
// x = 1 / (the samplers' anisotropy, r__tf_aniso)^2.
uniform float4 da_parallax3;

// Relief self-shadow. ONE means "nothing shaded" - exactly what shaders compiled WITHOUT
// steep parallax see, so multiplying by it is unconditionally safe.
static float da_parallax_shadow = 1.0h;
// Height at the found point and a "the parallax branch ran here" flag - debug only. The
// flag exists because "the correction is small" and "this code never runs here" look the
// same on screen without it.
static float da_parallax_height = 0.0h;
static float da_parallax_hit = 0.0h;

float4 tbase( float2 tc )
{
   return	s_base.Sample( smp_base, tc);
}

#if defined(ALLOW_STEEPPARALLAX) && defined(USE_STEEPPARALLAX)

// Relief self-shadow: a ray from the found point towards the sun over the same height map.
// Without it parallax reads as "the texture swims" - depth with no shade in the groove is
// scored by the eye as a defect. The largest single visual gain available in this shader,
// for one loop of samples. L_sun_dir_e comes from static_globals (shared/common.h), present
// in every shader including the G-buffer pass; it points ALONG the rays, hence the minus.
// The result goes into the ALBEDO - there is no free G-buffer channel (the packed fourth
// component of rt_Position holds hemi+mtl) - see deffer_base_bump.ps.
// The level of detail the anisotropic sampler would read the height map at: the minor axis of the
// footprint, no finer than the major one over the samplers' anisotropy. The search reads every
// height at this one level: an explicit-level read is one trilinear lookup where an anisotropic
// one takes up to sixteen, and the search takes up to forty-six reads a pixel. The march itself
// steps along the long axis of the footprint, which the anisotropic taps would have covered.
float da_parallax_lod( float2 dTcDx, float2 dTcDy )
{
	float2 dim;
	s_bumpX.GetDimensions( dim.x, dim.y );
	const float2 gx = dTcDx * dim;
	const float2 gy = dTcDy * dim;
	const float  lx = dot( gx, gx );
	const float  ly = dot( gy, gy );
	// Squared lengths, hence the half and the squared anisotropy.
	const float lod = 0.5 * log2( max( max( min( lx, ly ), max( lx, ly ) * da_parallax3.x ), 1e-8 ) );
	// Two levels are blended only in the middle 40% between them, still continuously; elsewhere the
	// read is one level: one bilinear lookup instead of two.
	const float level = floor( lod );
	return level + saturate( ( lod - level - 0.3 ) * 2.5 );
}

float da_parallax_selfshadow( float2 tc, float h0, float3 Lts, float scale, float lod )
{
	// Sun below the tangent plane: the surface is not turned to it anyway, lighting gives
	// zero on its own. Return ONE, not zero - zero would also cut the ambient and every
	// sun-averted wall would darken at once for no visible reason.
	if ( Lts.z <= 0.001h )
		return 1.0h;

	int    steps = (int)da_parallax2.z;
	float  inv   = 1.0h / steps;
	// Climb per step and the matching lateral shift. Dividing by Lts.z, as textbooks write,
	// is WRONG here: at a low sun the ray length goes to infinity and the shadow stretches
	// across the whole texture.
	float  dh   = ( 1.0h - h0 ) * inv;
	float2 dtc  = Lts.xy * scale * dh;

	float occ = 0.0h;
	[loop]
	for ( int i = 1; i <= steps; ++i )
	{
		float hr = h0 + dh * i;                                        // ray height
		// No later step can shade more: a height never passes one, and both the room above the ray
		// and the weight only shrink from here.
		if ( ( 1.0h - hr ) * ( 1.0h - i * inv ) <= occ )
			break;
		float hs = s_bumpX.SampleLevel( smp_base, tc + dtc * i, lod ).a; // surface height
		// Weighted by distance: the near wall of the groove shades harder than the far one -
		// dense shadow at the obstacle, soft at the edge, no stepping from the step count.
		occ = max( occ, ( hs - hr ) * ( 1.0h - i * inv ) );
	}

	// The knob IS the density: occlusion lives in height fractions and rarely passes 0.15,
	// so meaningful r__parallax_shadow values are units, not fractions.
	return saturate( 1.0h - occ * da_parallax.w );
}

void UpdateTC( inout p_bumped I)
{
	if (I.position.z < da_parallax.y)
	{
		float maxSamples = da_parallax2.x;
		float minSamples = da_parallax2.y;
		float fParallaxOffset = -da_parallax.z;

		float3	 eye = mul (float3x3(I.M1.x, I.M2.x, I.M3.x,
									 I.M1.y, I.M2.y, I.M3.y,
									 I.M1.z, I.M2.z, I.M3.z), -I.position.xyz);

		eye = normalize(eye);

		// Fade computed HERE, not at the end: needed twice - first to cut the step count by
		// distance, then to damp the offset itself.
		float	fParallaxFade 	= smoothstep(da_parallax.y, da_parallax.x, I.position.z);

		//	Calculate number of steps
		// Fewer steps not only at grazing angles but BY DISTANCE: a far wall covers a few
		// pixels, detail is invisible there, the minimum suffices. Zero saving at the
		// camera, the whole gain on the far end.
		float nNumSteps = lerp( minSamples, lerp( maxSamples, minSamples, eye.z ), fParallaxFade );

		float	fStepSize			= 1.0 / nNumSteps;
		float2	vDelta				= eye.xy * fParallaxOffset*1.2;
		float2	vTexOffsetPerStep	= fStepSize * vDelta;

		// Derivatives taken HERE, while control flow is uniform across the quad. Inside the
		// loop neighbouring pixels take different step counts, and any Sample without an
		// explicit mip gets derivatives from divergent flow - undefined by HLSL rules, and
		// in practice random per-pixel mip levels (the mush and ray smears on brickwork).
		// Mip 0 instead is wrong differently: a far slanted wall starts to shimmer.
		float2 dTcDx = ddx( I.tcdh.xy );
		float2 dTcDy = ddy( I.tcdh.xy );
		const float lod = da_parallax_lod( dTcDx, dTcDy );

		//	Prepare start data for cycle
		float2	vTexCurrentOffset	= I.tcdh;
		float	fCurrHeight			= 0.0;
		float	fCurrentBound		= 1.0;

		// [loop] is mandatory: the bound now comes from a constant buffer and cannot be
		// unrolled - without the attribute fxc either refuses or crashes without naming a
		// file or line (the SSR loop in soft water behaved exactly like that).
		// The search ends at the first step below the surface (the steps after it changed nothing).
		[loop]
		for( int i=0; i<nNumSteps && fCurrHeight < fCurrentBound; ++i )
		{
			vTexCurrentOffset += vTexOffsetPerStep;
			fCurrHeight = s_bumpX.SampleLevel( smp_base, vTexCurrentOffset.xy, lod ).a;
			fCurrentBound -= fStepSize;
		}

		// Binary refinement of the intersection instead of one linear estimate - the cure
		// for the "stairs" on brick edges. The linear search only brackets the hit; the old
		// code drew a line through the bracket, a first-order guess that works only when
		// height changes linearly between steps. Brickwork changes by a CLIFF, the guess
		// misses, and the miss is quantised by step length - stairs no step count fixes
		// (Tatarchuk, ATI 2006). Five halvings shrink the bracket 32x - the edge lands
		// inside a pixel - for five samples against the 8..32 of the linear search.
		float2	tcAbove = vTexCurrentOffset - vTexOffsetPerStep; // still ABOVE the surface
		float2	tcBelow = vTexCurrentOffset;                     // already BELOW it
		float	bAbove = fCurrentBound + fStepSize;
		float	bBelow = fCurrentBound;
		[unroll]
		for ( int b = 0; b < 5; ++b )
		{
			float2 tcMid = ( tcAbove + tcBelow ) * 0.5h;
			float  bMid  = ( bAbove  + bBelow  ) * 0.5h;
			float  hMid  = s_bumpX.SampleLevel( smp_base, tcMid, lod ).a;
			// Ray above the surface - move the near bound, otherwise the far one.
			if ( hMid < bMid ) { tcAbove = tcMid; bAbove = bMid; }
			else               { tcBelow = tcMid; bBelow = bMid; }
		}
		float2	vTexCoord = ( tcAbove + tcBelow ) * 0.5h;
		// Distance fade, same meaning as before: the OFFSET itself is damped to zero.
		vTexCoord = lerp( I.tcdh.xy, vTexCoord, fParallaxFade );

		//	Output the result
		I.tcdh = vTexCoord;

		// Self-shadow - at the same coordinates as the colour and with the SAME fade: at the
		// far border the relief is already flat and the shadow must vanish with it, or a
		// dark band hangs at the seam with no visible cause.
		if ( da_parallax.w > 0.001h )
		{
			float3 Lts = normalize( mul( float3x3(I.M1.x, I.M2.x, I.M3.x,
												  I.M1.y, I.M2.y, I.M3.y,
												  I.M1.z, I.M2.z, I.M3.z), -L_sun_dir_e ) );
#ifdef GRIZZLY_VULKAN
			// The height under the found point is read only where the sun is above the tangent plane: below it the
			// self-shadow is one without it (and the debug view of the height reads it everywhere).
			float  h0  = 0.0h;
			float  sh  = 1.0h;
			[branch] if ( Lts.z > 0.001h || da_parallax2.w > 0.5h )
			{
				h0 = s_bumpX.SampleLevel( smp_base, vTexCoord, lod ).a;
				sh = da_parallax_selfshadow( vTexCoord, h0, Lts, da_parallax.z * 1.2, lod );
			}
#else
			float  h0  = s_bumpX.SampleLevel( smp_base, vTexCoord, lod ).a;
			float  sh  = da_parallax_selfshadow( vTexCoord, h0, Lts, da_parallax.z * 1.2, lod );
#endif
			da_parallax_shadow = lerp( 1.0h, sh, fParallaxFade );
			da_parallax_height = h0;
		}
		da_parallax_hit = 1.0h;

#if defined(USE_TDETAIL) && defined(USE_STEEPPARALLAX)
		I.tcdbump = vTexCoord * dt_params;
#endif
	}

}

#elif	defined(USE_PARALLAX) || defined(USE_STEEPPARALLAX)

void UpdateTC( inout p_bumped I)
{
	float3	 eye = mul (float3x3(I.M1.x, I.M2.x, I.M3.x,
								 I.M1.y, I.M2.y, I.M3.y,
								 I.M1.z, I.M2.z, I.M3.z), -I.position.xyz);

	float	height	= s_bumpX.Sample( smp_base, I.tcdh).w;	//
			//height  /= 2;
			//height  *= 0.8;
			height	= height*(parallax.x) + (parallax.y);	//
	float2	new_tc  = I.tcdh + height * normalize(eye);	//

	//	Output the result
	I.tcdh	= new_tc;
}

#else	//	USE_PARALLAX

void UpdateTC( inout p_bumped I)
{
	;
}

#endif	//	USE_PARALLAX

surface_bumped sload_i( p_bumped I)
{
	surface_bumped	S;

	UpdateTC(I);	//	All kinds of parallax are applied here.

	float4 	Nu	= s_bump.Sample( smp_base, I.tcdh );		// IN:	normal.gloss
	float4 	NuE	= s_bumpX.Sample( smp_base, I.tcdh);	// IN:	normal_error.height

	S.base		= tbase(I.tcdh);				//	IN:  rgb.a
	S.normal	= Nu.wzy + (NuE.xyz - 1.0h);	//	(Nu.wzyx - .5h) + (E-.5)
	S.gloss		= Nu.x*Nu.x;					//	S.gloss = Nu.x*Nu.x;
	S.height	= NuE.z;
	//S.height	= 0;

#ifdef        USE_TDETAIL
#ifdef        USE_TDETAIL_BUMP
	float4 NDetail		= s_detailBump.Sample( smp_base, I.tcdbump);
	float4 NDetailX		= s_detailBumpX.Sample( smp_base, I.tcdbump);
	S.gloss				= S.gloss * NDetail.x * GLOSS_MUL;
	//S.normal			+= NDetail.wzy-.5;
	S.normal			+= NDetail.wzy + NDetailX.xyz - 1.0h; //	(Nu.wzyx - .5h) + (E-.5)

	float4 detail		= s_detail.Sample( smp_base, I.tcdbump);
	S.base.rgb			= S.base.rgb * detail.rgb * 2;

//	S.base.rgb			= float3(1,0,0);
#else        //	USE_TDETAIL_BUMP
	float4 detail		= s_detail.Sample( smp_base, I.tcdbump);
	S.base.rgb			= S.base.rgb * detail.rgb * 2;
	S.gloss				= S.gloss * detail.w * GLOSS_MUL;
#endif        //	USE_TDETAIL_BUMP
#endif

	return S;
}

surface_bumped sload_i( p_bumped I, float2 pixeloffset )
{
	surface_bumped	S;

   // apply offset
#ifdef	MSAA_ALPHATEST_DX10_1
   I.tcdh.xy += pixeloffset.x * ddx(I.tcdh.xy) + pixeloffset.y * ddy(I.tcdh.xy);
#endif

	UpdateTC(I);	//	All kinds of parallax are applied here.

	float4 	Nu	= s_bump.Sample( smp_base, I.tcdh );		// IN:	normal.gloss
	float4 	NuE	= s_bumpX.Sample( smp_base, I.tcdh);	// IN:	normal_error.height

	S.base		= tbase(I.tcdh);				//	IN:  rgb.a
	S.normal	= Nu.wzyx + (NuE.xyz - 1.0h);	//	(Nu.wzyx - .5h) + (E-.5)
	S.gloss		= Nu.x*Nu.x;					//	S.gloss = Nu.x*Nu.x;
	S.height	= NuE.z;
	//S.height	= 0;

#ifdef        USE_TDETAIL
#ifdef        USE_TDETAIL_BUMP
#ifdef MSAA_ALPHATEST_DX10_1
#if ( (!defined(ALLOW_STEEPPARALLAX) ) && defined(USE_STEEPPARALLAX) )
   I.tcdbump.xy += pixeloffset.x * ddx(I.tcdbump.xy) + pixeloffset.y * ddy(I.tcdbump.xy);
#endif
#endif

	float4 NDetail		= s_detailBump.Sample( smp_base, I.tcdbump);
	float4 NDetailX		= s_detailBumpX.Sample( smp_base, I.tcdbump);
	S.gloss				= S.gloss * NDetail.x * GLOSS_MUL;
	//S.normal			+= NDetail.wzy-.5;
	S.normal			+= NDetail.wzy + NDetailX.xyz - 1.0h; //	(Nu.wzyx - .5h) + (E-.5)

	float4 detail		= s_detail.Sample( smp_base, I.tcdbump);
	S.base.rgb			= S.base.rgb * detail.rgb * 2;

//	S.base.rgb			= float3(1,0,0);
#else        //	USE_TDETAIL_BUMP
#ifdef MSAA_ALPHATEST_DX10_1
   I.tcdbump.xy += pixeloffset.x * ddx(I.tcdbump.xy) + pixeloffset.y * ddy(I.tcdbump.xy);
#endif
	float4 detail		= s_detail.Sample( smp_base, I.tcdbump);
	S.base.rgb			= S.base.rgb * detail.rgb * 2;
	S.gloss				= S.gloss * detail.w * GLOSS_MUL;
#endif        //	USE_TDETAIL_BUMP
#endif

	return S;
}

surface_bumped sload ( p_bumped I)
{
      surface_bumped      S   = sload_i	(I);
		S.normal.z			*=	0.3;		//. make bump twice as contrast (fake, remove me if possible)

#ifdef	GBUFFER_OPTIMIZATION
	   S.height = 0;
#endif	//	GBUFFER_OPTIMIZATION
      return              S;
}

surface_bumped sload ( p_bumped I, float2 pixeloffset )
{
      surface_bumped      S   = sload_i	(I, pixeloffset );
		S.normal.z			*=	0.3;		//. make bump twice as contrast (fake, remove me if possible)
#ifdef	GBUFFER_OPTIMIZATION
	   S.height = 0;
#endif	//	GBUFFER_OPTIMIZATION
      return              S;
}

#endif
