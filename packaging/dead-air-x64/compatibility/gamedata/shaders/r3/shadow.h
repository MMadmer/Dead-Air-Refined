#pragma hlsl 2021
#ifndef	SHADOW_H
#define SHADOW_H

#include "common.h"

// The renderer names the side of the map (gvk_shader_options.inl). Here and not in a header of every shader: a shader is
// compiled anew for each size when it can read this.
#ifndef SMAP_size
#define SMAP_size        4096
#endif

// The shadow maps are texture arrays (the sun's cascades are its slices); the view bound starts at the pass's own slice.
Texture2DArray	s_smap : register(ps,t0);
#define SMAP_TC(tc) float3(tc, 0)

SamplerComparisonState		smp_smap;	//	Special comare sampler
sampler		smp_jitter;

Texture2D	jitter0;
Texture2D	jitter1;

//////////////////////////////////////////////////////////////////////////////////////////
// The lamps and the sun below its two top qualities
//////////////////////////////////////////////////////////////////////////////////////////

// A 5x5 tent from 9 bilinear compare taps (the optimized PCF of The Witness, DOOM Eternal's filter for
// every light): smooth and deterministic, nothing for TAA to resolve.
float shadow_pcf5(float4 tc)
{
	tc.xyz /= tc.w;
	static const float size = float(SMAP_size);
	static const float inv = 1.0 / float(SMAP_size);
	const float2 uv = tc.xy * size + 0.5;
	const float2 base = floor(uv);
	const float2 s = uv - base;
	const float2 origin = (base - 0.5) * inv;

	const float2 w0 = 4.0 - 3.0 * s;
	const float2 w1 = 7.0;
	const float2 w2 = 1.0 + 3.0 * s;
	const float2 o0 = (3.0 - 2.0 * s) / w0 - 2.0;
	const float2 o1 = (3.0 + s) / w1;
	const float2 o2 = s / w2 + 2.0;

	float sum = 0.0;
	sum += w0.x * w0.y * s_smap.SampleCmpLevelZero(smp_smap, SMAP_TC(origin + float2(o0.x, o0.y) * inv), tc.z).x;
	sum += w1.x * w0.y * s_smap.SampleCmpLevelZero(smp_smap, SMAP_TC(origin + float2(o1.x, o0.y) * inv), tc.z).x;
	sum += w2.x * w0.y * s_smap.SampleCmpLevelZero(smp_smap, SMAP_TC(origin + float2(o2.x, o0.y) * inv), tc.z).x;
	sum += w0.x * w1.y * s_smap.SampleCmpLevelZero(smp_smap, SMAP_TC(origin + float2(o0.x, o1.y) * inv), tc.z).x;
	sum += w1.x * w1.y * s_smap.SampleCmpLevelZero(smp_smap, SMAP_TC(origin + float2(o1.x, o1.y) * inv), tc.z).x;
	sum += w2.x * w1.y * s_smap.SampleCmpLevelZero(smp_smap, SMAP_TC(origin + float2(o2.x, o1.y) * inv), tc.z).x;
	sum += w0.x * w2.y * s_smap.SampleCmpLevelZero(smp_smap, SMAP_TC(origin + float2(o0.x, o2.y) * inv), tc.z).x;
	sum += w1.x * w2.y * s_smap.SampleCmpLevelZero(smp_smap, SMAP_TC(origin + float2(o1.x, o2.y) * inv), tc.z).x;
	sum += w2.x * w2.y * s_smap.SampleCmpLevelZero(smp_smap, SMAP_TC(origin + float2(o2.x, o2.y) * inv), tc.z).x;
	return sum / 144.0;
}

//////////////////////////////////////////////////////////////////////////////////////////
// The sun's extreme quality: a contact hardening 11x11 filter, its blocker search and its three widths in one pass
//////////////////////////////////////////////////////////////////////////////////////////

#if SUN_QUALITY>=4
#define FILTER_SIZE	11
#define FS  FILTER_SIZE
#define FS2 ( FILTER_SIZE / 2 )

static const float W2[11][11] =
                 { { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.0 },
			       { 0.0,0.2,1.0,1.0,1.0,1.0,1.0,1.0,1.0,0.2,0.0 },
			       { 0.0,0.2,1.0,1.0,1.0,1.0,1.0,1.0,1.0,0.2,0.0 },
			       { 0.0,0.2,1.0,1.0,1.0,1.0,1.0,1.0,1.0,0.2,0.0 },
			       { 0.0,0.2,1.0,1.0,1.0,1.0,1.0,1.0,1.0,0.2,0.0 },
			       { 0.0,0.2,1.0,1.0,1.0,1.0,1.0,1.0,1.0,0.2,0.0 },
			       { 0.0,0.2,1.0,1.0,1.0,1.0,1.0,1.0,1.0,0.2,0.0 },
			       { 0.0,0.2,1.0,1.0,1.0,1.0,1.0,1.0,1.0,0.2,0.0 },
			       { 0.0,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       };

static const float W1[11][11] =
                 { { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.0,0.0 },
			       { 0.0,0.0,0.2,1.0,1.0,1.0,1.0,1.0,0.2,0.0,0.0 },
			       { 0.0,0.0,0.2,1.0,1.0,1.0,1.0,1.0,0.2,0.0,0.0 },
			       { 0.0,0.0,0.2,1.0,1.0,1.0,1.0,1.0,0.2,0.0,0.0 },
			       { 0.0,0.0,0.2,1.0,1.0,1.0,1.0,1.0,0.2,0.0,0.0 },
			       { 0.0,0.0,0.2,1.0,1.0,1.0,1.0,1.0,0.2,0.0,0.0 },
			       { 0.0,0.0,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       };

static const float W0[11][11] =
                 { { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.1,0.1,0.1,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.1,1.0,0.1,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.1,0.1,0.1,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       { 0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0 },
			       };

float Fw( int r, int c, float fL )
{
	return        (1.0-fL) * (1.0-fL) * (1.0-fL) * W0[r][c] +
	       3.0f * (1.0-fL) * (1.0-fL) *   fL     * W1[r][c] +
	       3.0f *    fL    *    fL    * (1.0-fL) * W2[r][c] +
                     fL    *    fL    *   fL     * 1.0f;
}

#define SUN_WIDTH 300.0f

float4 Fw( int r, int c )
{
	return float4( W0[r][c], W1[r][c], W2[r][c], 1.0f );
}

float shadow_extreme_quality_fused( float3 tc )
{
    float4 s   = (0.0f).xxxx;
    float2 stc = ( SMAP_size * tc.xy ) + float2( 0.5, 0.5 );
    float2 tcs = floor( stc );
    float2 fc;
    int    row;
    int    col;
    float  w = 0.0;
    float  avgBlockerDepth = 0;
    float  blockerCount = 0;
    float  fRatio;
    float4 v1[ FS2 + 1 ];
    float2 v0[ FS2 + 1 ];

    fc     = stc - tcs;
    tc.xy  = tc.xy - ( fc * (1.0f/SMAP_size) );
    tc.z  -= 0.0001f;

    // filter shadow map samples using the dynamic weights
    [unroll(FS)]for( row = -FS2; row <= FS2; row += 2 )
    {
        [unroll]for( col = -FS2; col <= FS2; col += 2 )
        {
            float4 d4;

            d4 = s_smap.Gather( smp_nofilter, SMAP_TC(tc.xy + (1.0f/SMAP_size) * float2( col, row )) );
            float4 b4  = select( tc.zzzz <= d4, (0.0f).xxxx, (1.0f).xxxx );

            v1[(col+FS2)/2] = select( tc.zzzz <= d4, (1.0f).xxxx, (0.0f).xxxx );
            blockerCount += dot( b4, (1.0).xxxx );
            avgBlockerDepth += dot( d4, b4 );

            if( col == -FS2 )
            {
                s += ( 1 - fc.y ) * ( v1[0].w * ( Fw(row+FS2,0) -
                                      Fw(row+FS2,0) * fc.x ) + v1[0].z *
                                    ( fc.x * ( Fw(row+FS2,0) -
                                      Fw(row+FS2,1) ) +
                                      Fw(row+FS2,1) ) );
                s += (     fc.y ) * ( v1[0].x * ( Fw(row+FS2,0) -
                                      Fw(row+FS2,0) * fc.x ) +
                                      v1[0].y * ( fc.x * ( Fw(row+FS2,0) -
                                      Fw(row+FS2,1) ) +
                                      Fw(row+FS2,1) ) );
                if( row > -FS2 )
                {
                    s += ( 1 - fc.y ) * ( v0[0].x * ( Fw(row+FS2-1,0) -
                                          Fw(row+FS2-1,0) * fc.x ) + v0[0].y *
                                        ( fc.x * ( Fw(row+FS2-1,0) -
                                          Fw(row+FS2-1,1) ) +
                                          Fw(row+FS2-1,1) ) );
                    s += (     fc.y ) * ( v1[0].w * ( Fw(row+FS2-1,0) -
                                          Fw(row+FS2-1,0) * fc.x ) + v1[0].z *
                                        ( fc.x * ( Fw(row+FS2-1,0) -
                                          Fw(row+FS2-1,1) ) +
                                          Fw(row+FS2-1,1) ) );
                }
            }
            else if( col == FS2 )
            {
                s += ( 1 - fc.y ) * ( v1[FS2].w * ( fc.x * ( Fw(row+FS2,FS-2) -
                                      Fw(row+FS2,FS-1) ) +
                                      Fw(row+FS2,FS-1) ) + v1[FS2].z * fc.x *
                                      Fw(row+FS2,FS-1) );
                s += (     fc.y ) * ( v1[FS2].x * ( fc.x * ( Fw(row+FS2,FS-2) -
                                      Fw(row+FS2,FS-1) ) +
                                      Fw(row+FS2,FS-1) ) + v1[FS2].y * fc.x *
                                      Fw(row+FS2,FS-1) );
                if( row > -FS2 )
                {
                    s += ( 1 - fc.y ) * ( v0[FS2].x * ( fc.x *
                                        ( Fw(row+FS2-1,FS-2) -
                                          Fw(row+FS2-1,FS-1) ) +
                                          Fw(row+FS2-1,FS-1) ) +
                                          v0[FS2].y * fc.x * Fw(row+FS2-1,FS-1) );
                    s += (     fc.y ) * ( v1[FS2].w * ( fc.x *
                                        ( Fw(row+FS2-1,FS-2) -
                                          Fw(row+FS2-1,FS-1) ) +
                                          Fw(row+FS2-1,FS-1) ) +
                                          v1[FS2].z * fc.x * Fw(row+FS2-1,FS-1) );
                }
            }
            else
            {
                s += ( 1 - fc.y ) * ( v1[(col+FS2)/2].w * ( fc.x *
                                    ( Fw(row+FS2,col+FS2-1) -
                                      Fw(row+FS2,col+FS2+0) ) +
                                      Fw(row+FS2,col+FS2+0) ) +
                                      v1[(col+FS2)/2].z * ( fc.x *
                                    ( Fw(row+FS2,col+FS2-0) -
                                      Fw(row+FS2,col+FS2+1) ) +
                                      Fw(row+FS2,col+FS2+1) ) );
                s += (     fc.y ) * ( v1[(col+FS2)/2].x * ( fc.x *
                                    ( Fw(row+FS2,col+FS2-1) -
                                      Fw(row+FS2,col+FS2+0) ) +
                                      Fw(row+FS2,col+FS2+0) ) +
                                      v1[(col+FS2)/2].y * ( fc.x *
                                    ( Fw(row+FS2,col+FS2-0) -
                                      Fw(row+FS2,col+FS2+1) ) +
                                      Fw(row+FS2,col+FS2+1) ) );
                if( row > -FS2 )
                {
                    s += ( 1 - fc.y ) * ( v0[(col+FS2)/2].x * ( fc.x *
                                        ( Fw(row+FS2-1,col+FS2-1) -
                                          Fw(row+FS2-1,col+FS2+0) ) +
                                          Fw(row+FS2-1,col+FS2+0) ) +
                                          v0[(col+FS2)/2].y * ( fc.x *
                                        ( Fw(row+FS2-1,col+FS2-0) -
                                          Fw(row+FS2-1,col+FS2+1) ) +
                                          Fw(row+FS2-1,col+FS2+1) ) );
                    s += (     fc.y ) * ( v1[(col+FS2)/2].w * ( fc.x *
                                        ( Fw(row+FS2-1,col+FS2-1) -
                                          Fw(row+FS2-1,col+FS2+0) ) +
                                          Fw(row+FS2-1,col+FS2+0) ) +
                                          v1[(col+FS2)/2].z * ( fc.x *
                                        ( Fw(row+FS2-1,col+FS2-0) -
                                          Fw(row+FS2-1,col+FS2+1) ) +
                                          Fw(row+FS2-1,col+FS2+1) ) );
                }
            }

            if( row != FS2 )
            {
                v0[(col+FS2)/2] = v1[(col+FS2)/2].xy;
            }
        }
    }

    // compute ratio using formulas from PCSS
    if( blockerCount > 0.0 )
    {
        avgBlockerDepth /= blockerCount;
        fRatio = saturate( ( ( tc.z - avgBlockerDepth ) * SUN_WIDTH ) / avgBlockerDepth );
        fRatio *= fRatio;
    }
    else
    {
        fRatio = 0.0;
    }

    // sum up weights of dynamic filter matrix
    [unroll]for( row = 0; row < FS; ++row )
    {
       [unroll]for( col = 0; col < FS; ++col )
       {
          w += Fw(row,col,fRatio);
       }
    }

    return dot(s, float4((1.0f-fRatio)*(1.0f-fRatio)*(1.0f-fRatio),
						 3.0f * (1.0-fRatio)*(1.0-fRatio)*fRatio,
						 3.0f * fRatio*fRatio*(1.0-fRatio),
						 fRatio*fRatio*fRatio ) )/w;
}
#endif

//////////////////////////////////////////////////////////////////////////////////////////
// The sun's ultra quality: a 7x7 box from 16 bilinear compare taps
//////////////////////////////////////////////////////////////////////////////////////////

#define GS2 3

float dx10_0_hw_hq_7x7( float4 tc )
{
   tc.xyz /= tc.w;

   float  s   = 0.0;
   float2 stc = ( SMAP_size * tc.xy ) + float2( 0.5, 0.5 );
   float2 tcs = floor( stc );
   float2 fc;

   fc    = stc - tcs;
   tc.xy = tc.xy - ( fc * ( 1.0/SMAP_size ) );

   float2 pwAB = ( ( 2.0 ).xx - fc );
   float2 tcAB = ( 1.0/SMAP_size ).xx / pwAB;
   float2 tcM  = (0.5/SMAP_size ).xx;
   float2 pwGH = ( ( 1.0 ).xx + fc );
   float2 tcGH = (1.0/SMAP_size) * ( fc / pwGH );

   [unroll]for( int row = -GS2; row <= GS2; row += 2 )
   {
      [unroll]for( int col = -GS2; col <= GS2; col += 2 )
	  {
		// Texel offset folded into the coordinate (the same texel, SMAP_size is a power of two):
		// at SM 6.6 DXC cannot keep a sample offset from this loop an immediate value.
		const float2 tco = tc.xy + float2( col, row ) * ( 1.0/SMAP_size );
		if( row == -GS2 ) // top row
		{
			if( col == -GS2 ) // left
				s += ( pwAB.x * pwAB.y ) * s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tco + tcAB), tc.z ).x;
			else if( col == GS2 ) // right
				s += ( pwGH.x * pwAB.y ) * s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tco + float2( tcGH.x, tcAB.y)), tc.z ).x;
			else // center
				s += (    2.0 * pwAB.y ) * s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tco + float2( tcM.x, tcAB.y)), tc.z ).x;
		}
		else if( row == GS2 )  // bottom row
		{
			if( col == -GS2 ) // left
				s += ( pwAB.x * pwGH.y ) * s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tco + float2( tcAB.x, tcGH.y )), tc.z ).x;
			else if( col == GS2 ) // right
				s += ( pwGH.x * pwGH.y ) * s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tco + tcGH), tc.z ).x;
			else // center
				s += (    2.0 * pwGH.y ) * s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tco + float2( tcM.x, tcGH.y )), tc.z ).x;
		}
		else // center rows
		{
			if( col == -GS2 ) // left
				s += ( pwAB.x * 2.0    ) * s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tco + float2( tcAB.x, tcM.y )), tc.z ).x;
			else if( col == GS2 ) // right
				s += ( pwGH.x * 2.0    ) * s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tco + float2( tcGH.x, tcM.y)),  tc.z ).x;
			else // center
				s += (    2.0 * 2.0    ) * s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tco + tcM), tc.z ).x;
		}
      }
	}

    return s/49.0;
}

#ifdef GVK_SUN_MM_READ
//	The exact early-out of the sun's filter (gvk_sun_minmax*.ps). s_sun_mm holds, per 8x8 block
//	of a cascade, the depth range of the 3x3 blocks round it: texels [8b-8, 8b+15], which holds every texel the 7x7
//	([tcs-4, tcs+3]) and the fused 11x11 ([tcs-6, tcs+5]) filters gather. A receiver nearer than all of them is lit
//	by every tap, one beyond all of them is shadowed by every tap, and the filter answers 1 or 0 then. The blocks at
//	the map's border are left to the filter: there the sampler's addressing decides.
Texture2D<float2>	s_sun_mm;
//	x: the cascade's first row in s_sun_mm, y: the blocks per side.
uniform float4		gvk_sun_mm;

//	1 lit, 0 shadowed, -1 the filter decides.
float gvk_sun_uniform( float3 tc )
{
   const float2 tcs = floor( ( SMAP_size * tc.xy ) + float2( 0.5, 0.5 ) );
   const int2   b   = int2( floor( tcs * 0.125 ) );
   const int    n   = int( gvk_sun_mm.y );
   [branch] if( any( b < 1 ) || any( b > n - 2 ) )
      return -1.0;
   const float2 r = s_sun_mm.Load( int3( b.x, b.y + int( gvk_sun_mm.x ), 0 ) );
   //	The margin keeps the answer the filter's when the compiler computes tc.z another way by an ulp.
   [branch] if( tc.z <= r.x - 2e-6 )
      return 1.0;
   [branch] if( tc.z - 0.0001 > r.y + 2e-6 )
      return 0.0;
   return -1.0;
}
#endif

float shadow_hw_hq( float4 tc )
{
#ifdef GVK_SUN_MM_READ
	const float gvk_u = gvk_sun_uniform( tc.xyz / tc.w );
	[branch] if( gvk_u >= 0.0 )
		return gvk_u;
#endif
#if SUN_QUALITY>=4
	return shadow_extreme_quality_fused( tc.xyz / tc.w );
#else
	return dx10_0_hw_hq_7x7( tc );
#endif
}

float shadow( float4 tc )
{
#ifdef USE_ULTRA_SHADOWS
	return shadow_hw_hq( tc );
#else
	return shadow_pcf5( tc );
#endif
}

float 	shadow_rain 	(float4 tc, float2 tcJ)			// jittered sampling
{
	tc.xyz /= tc.w;

	const float scale = (4.0f / float(SMAP_size));
	const float4 jitter = jitter0.Sample(smp_linear, tcJ) * scale;
	const float4 first = s_smap.GatherCmpRed(smp_smap, SMAP_TC(tc.xy + jitter.xy), tc.z);
	const float4 second = s_smap.GatherCmpRed(smp_smap, SMAP_TC(tc.xy + jitter.wz), tc.z);

	return dot(first + second, 1.0h / 8.0h);
}

//////////////////////////////////////////////////////////////////////////////////////////
// The other names of the original game's header: a mod's copy of a light shader calls them. The filters are the lamps'.
//////////////////////////////////////////////////////////////////////////////////////////

float4 	test 		(float4 tc, float2 offset)
{
	tc.xyz 	/= tc.w;
	return s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tc.xy + offset), tc.z).x;
}

float sample_hw_pcf (float4 tc,float4 shift)
{
	return test( tc, shift.xy * ( 0.6f / float(SMAP_size) ) ).x;
}

float shadow_volumetric( float4 tc )				{ return sample_hw_pcf( tc, float4( -1, -1, 0, 0 ) ); }
float shadow_hw( float4 tc )						{ return shadow_pcf5( tc ); }
half shadow_high( float4 tc )						{ return shadow_pcf5( tc ); }
half shadowtest_sun( float4 tc, float4 tcJ )		{ return shadow_pcf5( tc ); }
float shadowtest( float4 tc, float4 tcJ )			{ return shadow_pcf5( tc ); }
float shadow_dx10_1( float4 tc, float2 tcJ, float2 pos2d )	{ return shadow( tc ); }
float shadow_dx10_1_sunshafts( float4 tc, float2 pos2d )	{ return shadow_pcf5( tc ); }

//////////////////////////////////////////////////////////////////////////////////////////
#ifdef  USE_SUNMASK
float3x4 m_sunmask;	// view space -> world space
#include "da_clouds.h"
#include "da_smoke_shadow.h"

float sunmask( float4 P )
{
	// The receiver's world position, up the sun ray to the deck plane, into the same
	// coverage field the visible deck is drawn from (da_clouds.h): the shadow on the ground
	// is the shadow of the cloud overhead. m_sunmask is bound as view->world by every sun
	// pass (da_cloud_shadow_xform). The smoke of the effects takes its part below the clouds.
	const bool clouds = da_cloud_params2.w >= 0.003f, smoke = da_smoke_casts();
	[branch] if ( !clouds && !smoke )
		return 1.0f;
	const float3 Pw = mul( m_sunmask, P ).xyz;
	float left = 1.0f;
	[branch] if ( clouds )
		left = da_cloud_transmittance( s_lmap, Pw );
	[branch] if ( smoke )
		left *= da_smoke_transmittance( Pw );
	return left;
}
#else
float sunmask( float4 P ) { return 1.h; }
#endif
//////////////////////////////////////////////////////////////////////////////////////////
uniform float4x4	m_shadow;

#endif
