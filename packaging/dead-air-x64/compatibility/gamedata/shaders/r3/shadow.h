#ifndef	SHADOW_H
#define SHADOW_H

#include "common.h"

//uniform	sampler	s_smap	: register(ps,s0);	// 2D/cube shadowmap
//Texture2D<float>	s_smap;		// 2D/cube shadowmap
#ifdef SMAP_ARRAY
//	DirectX 12: the sun cascades are one texture array and D3D12 cannot view a slice past the
//	first as a Texture2D. The bound view starts at the cascade, so slice 0 is the cascade.
Texture2DArray	s_smap : register(ps,t0);
#define SMAP_TC(tc) float3(tc, 0)
#else
//	Used for RGBA texture too ?!
Texture2D	s_smap : register(ps,t0);		// 2D/cube shadowmap
#define SMAP_TC(tc) tc
#endif

Texture2D<float>	s_smap_minmax;		// 2D/cube shadowmap
#include "gather.ps"

SamplerComparisonState		smp_smap;	//	Special comare sampler
sampler		smp_jitter;

Texture2D	jitter0;
Texture2D	jitter1;
//uniform sampler2D	jitter2;
//uniform sampler2D	jitter3;
//uniform float4 		jitterS;

Texture2D	jitterMipped;

#ifndef USE_ULTRA_SHADOWS
#define	KERNEL	0.6f
#else
#define	KERNEL	1.0f
#endif

float modify_light( float light )
{
   return ( light > 0.7 ? 1.0 : lerp( 0.0, 1.0, saturate( light / 0.7 ) ) );
}

//////////////////////////////////////////////////////////////////////////////////////////
// hardware + PCF
//////////////////////////////////////////////////////////////////////////////////////////
float sample_hw_pcf (float4 tc,float4 shift)
{
	static const float 	ts = KERNEL / float(SMAP_size);

	tc.xyz 	/= tc.w;
	tc.xy 	+= shift.xy * ts;

	return s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tc.xy), tc.z).x;
}

float sample_hw_pcf_projected(float3 tc, float2 shift)
{
	static const float ts = KERNEL / float(SMAP_size);
	tc.xy += shift * ts;
	return s_smap.SampleCmpLevelZero(smp_smap, SMAP_TC(tc.xy), tc.z).x;
}

#define GS2 3

float shadow_hw( float4 tc )
{
  	float	s0		= sample_hw_pcf( tc, float4( -1, -1, 0, 0) );
  	float	s1		= sample_hw_pcf( tc, float4( +1, -1, 0, 0) );
  	float	s2		= sample_hw_pcf( tc, float4( -1, +1, 0, 0) );
  	float	s3		= sample_hw_pcf( tc, float4( +1, +1, 0, 0) );

	return	(s0+s1+s2+s3)/4.h;
}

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

float shadow_hw_projected(float3 tc)
{
	float4 samples;
	samples.x = sample_hw_pcf_projected(tc, float2(-1, -1));
	samples.y = sample_hw_pcf_projected(tc, float2(1, -1));
	samples.z = sample_hw_pcf_projected(tc, float2(-1, 1));
	samples.w = sample_hw_pcf_projected(tc, float2(1, 1));
	return dot(samples, 0.25h);
}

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

#define BLOCKER_FILTER_SIZE	11
#define BFS  BLOCKER_FILTER_SIZE
#define BFS2 ( BLOCKER_FILTER_SIZE / 2 )

#define SUN_WIDTH 300.0f

// uses gather for DX11/10.1 and visibilty encoding for DX10.0
float shadow_extreme_quality( float3 tc )
{
   float  s   = 0.0f;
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
   float2 off;

   fc     = stc - tcs;
   tc.xy  = tc.xy - ( (1.0f/SMAP_size) * fc );
   tc.z  -= 0.0001f;

#if defined(SM_4_1) || defined( SM_5)
    // find number of blockers and sum up blocker depth
    [unroll]for( row = -BFS2; row <= BFS2; row += 2 )
    {
        [unroll]for( col = -BFS2; col <= BFS2; col += 2 )
        {
            float4 d4 = s_smap.Gather( smp_nofilter, SMAP_TC(tc.xy), int2( col, row ) );
            float4 b4 = ( tc.zzzz <= d4 ) ? (0.0f).xxxx : (1.0f).xxxx;

            blockerCount += dot( b4, (1.0f).xxxx );
            avgBlockerDepth += dot( d4, b4 );
        }
    }
#else // SM_4_0
	uint vmask[ FS + 1 ];

    [unroll]for( col = 0; col <= FS; ++col )
		vmask[ col ] = uint(0);

	[unroll(11)]for( row = -FS2; row <= FS2; row +=2 )
    {
       [unroll]for( int col = -FS2; col <= FS2; col +=2 )
        {
            float4 d4;
            float  b;

			d4.w = s_smap.SampleLevel( smp_nofilter, SMAP_TC(tc.xy), 0, int2( col, row ) ).x;
			b = ( tc.z <= d4.w ) ? (0.0f) : (1.0f);
			vmask[ col + FS2 + 0 ] += ( ( tc.z <= d4.w ) ? ( uint(1) << uint( row + FS2 + 0 ) ) : uint(0) );
			blockerCount     += b;
            avgBlockerDepth  += d4.w * b;

			d4.z = s_smap.SampleLevel( smp_nofilter, SMAP_TC(tc.xy), 0, int2( col+1, row ) ).x;
			b = ( tc.z <= d4.z ) ? (0.0f) : (1.0f);
			vmask[ col + FS2 + 1 ] += ( ( tc.z <= d4.z ) ? ( uint(1) << uint( row + FS2 + 0 ) ) : uint(0) );
			blockerCount     += b;
            avgBlockerDepth  += d4.z * b;

			d4.x = s_smap.SampleLevel( smp_nofilter, SMAP_TC(tc.xy), 0, int2( col, row+1 ) ).x;
			vmask[ col + FS2 + 0 ] += ( ( tc.z <= d4.x ) ? ( uint(1) << uint( row + FS2 + 1 ) ) : uint(0) );
			b = ( tc.z <= d4.x ) ? (0.0f) : (1.0f);
			blockerCount     += b;
            avgBlockerDepth  += d4.x * b;

			d4.y = s_smap.SampleLevel( smp_nofilter, SMAP_TC(tc.xy), 0, int2( col+1, row+1 ) ).x;
			vmask[ col + FS2 + 1 ] += ( ( tc.z <= d4.y ) ? ( uint(1) << uint( row + FS2 + 1 ) ) : uint(0) );
			b = ( tc.z <= d4.y ) ? (0.0f) : (1.0f);
			blockerCount     += b;
            avgBlockerDepth  += d4.y * b;
        }
    }
#endif

   // compute ratio average blocker depth vs. pixel depth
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

   [unroll]for( row = 0; row < FS; ++row )
   {
      [unroll]for( col = 0; col < FS; ++col )
         w += Fw(row,col,fRatio);
   }

    // filter shadow map samples using the dynamic weights
    [unroll(11)]for( row = -FS2; row <= FS2; row += 2 )
    {
        [unroll]for( int col = -FS2; col <= FS2; col += 2 )
        {
#if ( defined(SM_5) ) || ( defined(SM_4_1) )
#ifdef SM_5
            v1[(col+FS2)/2] = s_smap.GatherCmpRed( smp_smap, SMAP_TC(tc.xy), tc.z,
                                                   int2( col, row ) );
#else // SM_4_1
            float4 d4 = s_smap.Gather( smp_linear, SMAP_TC(tc.xy), int2( col, row ) );
            v1[(col+FS2)/2] = ( tc.zzzz <= d4 ) ? (1.0f).xxxx : (0.0f).xxxx;
#endif
#else
            v1[(col+FS2)/2].w = ( ( vmask[ col + FS2 + 0 ] & ( uint(1) << uint( row + FS2 + 0 ) ) ) ? 1.0f : 0.0f );
            v1[(col+FS2)/2].z = ( ( vmask[ col + FS2 + 1 ] & ( uint(1) << uint( row + FS2 + 0 ) ) ) ? 1.0f : 0.0f );
            v1[(col+FS2)/2].x = ( ( vmask[ col + FS2 + 0 ] & ( uint(1) << uint( row + FS2 + 1 ) ) ) ? 1.0f : 0.0f );
            v1[(col+FS2)/2].y = ( ( vmask[ col + FS2 + 1 ] & ( uint(1) << uint( row + FS2 + 1 ) ) ) ? 1.0f : 0.0f );
#endif
		  if( col == -FS2 )
		  {
			 s += ( 1 - fc.y ) * ( v1[0].w * ( Fw(row+FS2,0,fRatio) - Fw(row+FS2,0,fRatio) * fc.x ) + v1[0].z * ( fc.x * ( Fw(row+FS2,0,fRatio) - Fw(row+FS2,1,fRatio) ) +  Fw(row+FS2,1,fRatio) ) );
			 s += (     fc.y ) * ( v1[0].x * ( Fw(row+FS2,0,fRatio) - Fw(row+FS2,0,fRatio) * fc.x ) + v1[0].y * ( fc.x * ( Fw(row+FS2,0,fRatio) - Fw(row+FS2,1,fRatio) ) +  Fw(row+FS2,1,fRatio) ) );
			 if( row > -FS2 )
			 {
				s += ( 1 - fc.y ) * ( v0[0].x * ( Fw(row+FS2-1,0,fRatio) - Fw(row+FS2-1,0,fRatio) * fc.x ) + v0[0].y * ( fc.x * ( Fw(row+FS2-1,0,fRatio) - Fw(row+FS2-1,1,fRatio) ) +  Fw(row+FS2-1,1,fRatio) ) );
				s += (     fc.y ) * ( v1[0].w * ( Fw(row+FS2-1,0,fRatio) - Fw(row+FS2-1,0,fRatio) * fc.x ) + v1[0].z * ( fc.x * ( Fw(row+FS2-1,0,fRatio) - Fw(row+FS2-1,1,fRatio) ) +  Fw(row+FS2-1,1,fRatio) ) );
			 }
		  }
		  else if( col == FS2 )
		  {
			 s += ( 1 - fc.y ) * ( v1[FS2].w * ( fc.x * ( Fw(row+FS2,FS-2,fRatio) - Fw(row+FS2,FS-1,fRatio) ) + Fw(row+FS2,FS-1,fRatio) ) + v1[FS2].z * fc.x * Fw(row+FS2,FS-1,fRatio) );
			 s += (     fc.y ) * ( v1[FS2].x * ( fc.x * ( Fw(row+FS2,FS-2,fRatio) - Fw(row+FS2,FS-1,fRatio) ) + Fw(row+FS2,FS-1,fRatio) ) + v1[FS2].y * fc.x * Fw(row+FS2,FS-1,fRatio) );
			 if( row > -FS2 )
			 {
				s += ( 1 - fc.y ) * ( v0[FS2].x * ( fc.x * ( Fw(row+FS2-1,FS-2,fRatio) - Fw(row+FS2-1,FS-1,fRatio) ) + Fw(row+FS2-1,FS-1,fRatio) ) + v0[FS2].y * fc.x * Fw(row+FS2-1,FS-1,fRatio) );
				s += (     fc.y ) * ( v1[FS2].w * ( fc.x * ( Fw(row+FS2-1,FS-2,fRatio) - Fw(row+FS2-1,FS-1,fRatio) ) + Fw(row+FS2-1,FS-1,fRatio) ) + v1[FS2].z * fc.x * Fw(row+FS2-1,FS-1,fRatio) );
			 }
		  }
		  else
		  {
			 s += ( 1 - fc.y ) * ( v1[(col+FS2)/2].w * ( fc.x * ( Fw(row+FS2,col+FS2-1,fRatio) - Fw(row+FS2,col+FS2+0,fRatio) ) + Fw(row+FS2,col+FS2+0,fRatio) ) +
						           v1[(col+FS2)/2].z * ( fc.x * ( Fw(row+FS2,col+FS2-0,fRatio) - Fw(row+FS2,col+FS2+1,fRatio) ) + Fw(row+FS2,col+FS2+1,fRatio) ) );
			 s += (     fc.y ) * ( v1[(col+FS2)/2].x * ( fc.x * ( Fw(row+FS2,col+FS2-1,fRatio) - Fw(row+FS2,col+FS2+0,fRatio) ) + Fw(row+FS2,col+FS2+0,fRatio) ) +
						           v1[(col+FS2)/2].y * ( fc.x * ( Fw(row+FS2,col+FS2-0,fRatio) - Fw(row+FS2,col+FS2+1,fRatio) ) + Fw(row+FS2,col+FS2+1,fRatio) ) );
			 if( row > -FS2 )
			 {
				s += ( 1 - fc.y ) * ( v0[(col+FS2)/2].x * ( fc.x * ( Fw(row+FS2-1,col+FS2-1,fRatio) - Fw(row+FS2-1,col+FS2+0,fRatio) ) + Fw(row+FS2-1,col+FS2+0,fRatio) ) +
							          v0[(col+FS2)/2].y * ( fc.x * ( Fw(row+FS2-1,col+FS2-0,fRatio) - Fw(row+FS2-1,col+FS2+1,fRatio) ) + Fw(row+FS2-1,col+FS2+1,fRatio) ) );
				s += (     fc.y ) * ( v1[(col+FS2)/2].w * ( fc.x * ( Fw(row+FS2-1,col+FS2-1,fRatio) - Fw(row+FS2-1,col+FS2+0,fRatio) ) + Fw(row+FS2-1,col+FS2+0,fRatio) ) +
							          v1[(col+FS2)/2].z * ( fc.x * ( Fw(row+FS2-1,col+FS2-0,fRatio) - Fw(row+FS2-1,col+FS2+1,fRatio) ) + Fw(row+FS2-1,col+FS2+1,fRatio) ) );
			 }
	      }
		  if( row != FS2 )
			v0[(col+FS2)/2] = v1[(col+FS2)/2].xy;
	   }
   }

   return s/w;
}

float4 Fw( int r, int c )
{
	return float4( W0[r][c], W1[r][c], W2[r][c], 1.0f );
}

//======================================================================================
// This shader computes the contact hardening shadow filter
//======================================================================================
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
    float2 off;

    fc     = stc - tcs;
    tc.xy  = tc.xy - ( fc * (1.0f/SMAP_size) );
    tc.z  -= 0.0001f;

    // filter shadow map samples using the dynamic weights
    [unroll(FS)]for( row = -FS2; row <= FS2; row += 2 )
    {
        [unroll]for( col = -FS2; col <= FS2; col += 2 )
        {
            float4 d4;

#ifndef PS_4
            d4 = s_smap.Gather( smp_nofilter, SMAP_TC(tc.xy + (1.0f/SMAP_size) * float2( col, row )) );
#else
			d4.w = s_smap.SampleLevel( smp_nofilter, SMAP_TC(tc.xy + (1.0f/SMAP_size) * float2( col, row )), 0 ).x;
			d4.z = s_smap.SampleLevel( smp_nofilter, SMAP_TC(tc.xy + (1.0f/SMAP_size) * float2( col+1, row )) , 0 ).x;
			d4.y = s_smap.SampleLevel( smp_nofilter, SMAP_TC(tc.xy + (1.0f/SMAP_size) * float2( col+1, row+1 )), 0 ).x;
			d4.x = s_smap.SampleLevel( smp_nofilter, SMAP_TC(tc.xy + (1.0f/SMAP_size) * float2( col, row+1 )), 0 ).x;
#endif
            float4 b4  = ( tc.zzzz <= d4 ) ? (0.0f).xxxx : (1.0f).xxxx;

            v1[(col+FS2)/2] = ( tc.zzzz <= d4 ) ? (1.0f).xxxx : (0.0f).xxxx;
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

#ifdef SM_4_1

float dx10_1_hw_hq_7x7( float3 tc )
{
   float  s = 0.0f;
   float2 stc = ( SMAP_size * tc.xy ) + float2( 0.5, 0.5 );
   float2 tcs = floor( stc );
   float2 fc;
   int    row;
   int    col;

   fc.xy = stc - tcs;
   tc.xy = tcs * ( 1.0 / SMAP_size );

   // loop over the rows
   [unroll]for( row = -GS2; row <= GS2; row += 2 )
   {
       [unroll]for( col = -GS2; col <= GS2; col += 2 )
       {
            float4 v = ( tc.zzzz <= s_smap.Gather( smp_nofilter, SMAP_TC(tc.xy), int2( col, row ) ) ) ? (1.0).xxxx : (0.0).xxxx;

            if( row == -GS2 ) // top row
            {
                if( col == -GS2 ) // left
                    s += dot( float4( 1.0-fc.x, 1.0, 1.0-fc.y, (1.0-fc.x)*(1.0-fc.y) ), v );
                else if( col == GS2 ) // right
                    s += dot( float4( 1.0f, fc.x, fc.x*(1.0-fc.y), 1.0-fc.y ), v );
                else // center
                    s += dot( float4( 1.0, 1.0, 1.0-fc.y, 1.0-fc.y ), v );
            }
            else if( row == GS2 )  // bottom row
            {
                if( col == -GS2 ) // left
                    s += dot( float4( (1.0-fc.x)*fc.y, fc.y, 1.0, (1.0-fc.x) ), v );
                else if( col == GS2 ) // right
                    s += dot( float4( fc.y, fc.x*fc.y, fc.x, 1.0 ), v );
                else // center
                    s += dot( float4(fc.yy,1.0,1.0), v );
            }
            else // center rows
            {
                if( col == -GS2 ) // left
                    s += dot( float4( (1.0-fc.x), 1.0, 1.0, (1.0-fc.x) ), v );
                else if( col == GS2 ) // right
                    s += dot( float4( 1.0, fc.x, fc.x, 1.0 ), v );
                else // center
                    s += dot( (1.0).xxxx, v );
            }
        }
   }

   return s*(1.0/49.0);
}

#endif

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

#ifdef SM_MINMAX
bool cheap_reject( float3 tc, inout bool full_light )
{
   float4 plane0  = sm_minmax_gather( tc.xy, int2( -1,-1 ) );
   float4 plane1  = sm_minmax_gather( tc.xy, int2(  1,-1 ) );
   float4 plane2  = sm_minmax_gather( tc.xy, int2( -1, 1 ) );
   float4 plane3  = sm_minmax_gather( tc.xy, int2(  1, 1 ) );
   bool plane     = all( ( plane0 >= (0).xxxx ) * ( plane1 >= (0).xxxx ) * ( plane2 >= (0).xxxx ) * ( plane3 >= (0).xxxx ) );

   [flatten] if( !plane ) // if there are no proper plane equations in the support region
   {
      bool no_plane  = all( ( plane0 < (0).xxxx ) * ( plane1 < (0).xxxx ) * ( plane2 < (0).xxxx ) * ( plane3 < (0).xxxx ) );
      float4 z       = ( tc.z - 0.0005 ).xxxx;
      bool reject    = all( ( z > -plane0 ) * ( z > -plane1 ) * ( z > -plane2 ) * ( z > -plane3 ) );
      [flatten] if( no_plane && reject )
      {
         full_light = false;
         return true;
      }
      else
      {
         return false;
      }
   }
   else // plane equation detected
   {
      // compute corrected z for texel pos
      static const float scale = float( SMAP_size / 4 );
      float2 fc  = frac( tc.xy * scale );
      float  z   = lerp( lerp( plane0.y, plane1.x, fc.x ), lerp( plane2.z, plane3.w, fc.x ), fc.y );

      // do minmax test with new z
      full_light = ( ( tc.z - 0.0001 ) <= z );

      return true;
   }
}

#endif	//	SM_MINMAX

#if defined(GRIZZLY_VULKAN) && defined(GVK_SUN_MM_READ)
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
#ifdef SM_MINMAX
#if defined(GRIZZLY_VULKAN) && defined(GVK_SUN_MM_READ)
   //	The exact answer first: where the blocks decide, the stock reject below says the same after four gathers.
   const float gvk_u = gvk_sun_uniform( tc.xyz / tc.w );
   [branch] if( gvk_u >= 0.0 )
      return gvk_u;
#endif
   bool   full_light = false;
   bool   cheap_path = cheap_reject( tc.xyz / tc.w, full_light );

   [branch] if( cheap_path )
   {
      [branch] if( full_light == true )
         return 1.0;
      else
         return sample_hw_pcf( tc, (0).xxxx );
   }
   else
   {
#if SUN_QUALITY>=4 // extreme quality
      return shadow_extreme_quality_fused( tc.xyz / tc.w );
#else // SUN_QUALITY<4
#ifdef SM_4_1
      return dx10_1_hw_hq_7x7( tc.xyz / tc.w );
#else // SM_4_1
      return dx10_0_hw_hq_7x7( tc );
#endif // SM_4_1
#endif //SUN_QUALITY==4
   }
#else //	SM_MINMAX
#if defined(GRIZZLY_VULKAN) && defined(GVK_SUN_MM_READ)
      const float gvk_u = gvk_sun_uniform( tc.xyz / tc.w );
      [branch] if( gvk_u >= 0.0 )
         return gvk_u;
#endif
#if SUN_QUALITY>=4 // extreme quality
      return shadow_extreme_quality_fused( tc.xyz / tc.w );
#else // SUN_QUALITY<4
#ifdef SM_4_1
      return dx10_1_hw_hq_7x7( tc.xyz / tc.w );
#else // SM_4_1
      return dx10_0_hw_hq_7x7( tc );
#endif // SM_4_1
#endif //SUN_QUALITY==4
#endif //	SM_MINMAX
}

//////////////////////////////////////////////////////////////////////////////////////////
//	D24X8+PCF
//////////////////////////////////////////////////////////////////////////////////////////

float4 	test 		(float4 tc, float2 offset)
{

//	float4	tcx	= float4 (tc.xy + tc.w*offset, tc.zw);
//	return 	tex2Dproj (s_smap,tcx);

	tc.xyz 	/= tc.w;
	tc.xy 	+= offset;
	return s_smap.SampleCmpLevelZero( smp_smap, SMAP_TC(tc.xy), tc.z).x;
}

/*half 	shadowtest_sun 	(float4 tc, float4 tcJ)			// jittered sampling
{
	half4	r;

	const 	float 	scale 	= (0.5f/float(SMAP_size));

	float  	texsize = 2*SMAP_size;
	float2 	tc_J	= tc.xy/tc.w*texsize/8.0f;
	float2 	fr 		= frac(tc_J)*.5f;

//	half4	J0 	= tex2D	(jitter0,fr)*scale;
//	half4	J1 	= tex2D	(jitter1,fr)*scale*2;
	float4	J0 	= jitter0.Sample( smp_jitter, fr )*scale;
//	float4	J1 	= jitter1.Sample( smp_jitter, fr )*scale;

	float k = 0.99f/float(SMAP_size);
	r.x 	= test 	(tc,J0.xy+float2(-k,-k)).x;
	r.y 	= test 	(tc,J0.wz+float2( k,-k)).y;

 	r.z		= test	(tc,J0.xy+float2(-k, k)).z;
 	r.w		= test	(tc,J0.wz+float2( k, k)).x;

	half4	f;
	float k1 = 1.5f/float(SMAP_size);
	f.x 	= test 	(tc,-J0.xy+float2(-k1,0)).x;
	f.y 	= test 	(tc,-J0.wz+float2( 0,-k1)).y;

	f.z		= test	(tc,-J0.xy+float2( k1, 0)).z;
 	f.w		= test	(tc,-J0.wz+float2( 0, k1)).x;

	half res = ( r.x + r.y + r.z + r.w + f.x + f.y + f.z + f.w )*1.h/(4.h + 4.h );
	return res;
}*/
half 	shadowtest_sun 	(float4 tc, float4 tcJ)			// jittered sampling
{
	half4	r;

	//	const 	float 	scale 	= (2.0f/float(SMAP_size));
	const 	float 	scale 	= (0.7f/float(SMAP_size));


	float2 	tc_J	= frac(tc.xy/tc.w*SMAP_size/4.0f )*.5f;
	float4	J0		= jitter0.Sample(smp_jitter,tc_J)*scale;
	//half4	J1 	= tex2D	(jitter1,tc_J)*scale;

	const float k = .5f/float(SMAP_size);
	r.x 	= test 	(tc, J0.xy+half2(-k,-k)).x;
	r.y 	= test 	(tc, J0.wz+half2( k,-k)).y;
	r.z		= test	(tc,-J0.xy+half2(-k, k)).z;
	r.w		= test	(tc,-J0.wz+half2( k, k)).x;

	return	dot(r,1.h/4.h);
}

half 	shadow_high 	(float4 tc)			// jittered sampling
{

	const	float 	scale 	= (0.5f/float(SMAP_size));

	float2 	tc_J	= frac(tc.xy/tc.w*SMAP_size/4.0f )*.5f;
	float4	J0 		=	jitter0.Sample	(smp_jitter,tc_J)*scale;

	const float k = 1.f/float(SMAP_size);
	half4	r;
	r.x 	= test 	(tc,J0.xy+half2(-k,-k)).x;
	r.y 	= test 	(tc,J0.wz+half2( k,-k)).y;

	r.z		= test	(tc,J0.xy+half2(-k, k)).z;
	r.w		= test	(tc,J0.wz+half2( k, k)).x;


	const float k1 = 1.3f/float(SMAP_size);
	half4	r1;
	r1.x 	= test 	(tc,-J0.xy+half2(-k1,0)).x;
	r1.y 	= test 	(tc,-J0.wz+half2( 0,-k1)).y;

	r1.z	= test	(tc,-2*J0.xy+half2( k1, 0)).z;
	r1.w	= test	(tc,-2*J0.wz+half2( 0, k1)).x;

	return ( r.x + r.y + r.z + r.w + r1.x + r1.y + r1.z + r1.w )*1.h/8.h;
}

float shadow( float4 tc )
{
#ifdef USE_ULTRA_SHADOWS
#	ifdef SM_MINMAX
		return modify_light( shadow_hw_hq( tc ) );
#	else
		return shadow_hw_hq( tc );
#	endif
#else
		// The local lights: the 9-tap tent instead of the stock 4-tap box.
		return shadow_pcf5		(tc);
#endif
}

float shadow_volumetric( float4 tc )
{
	return sample_hw_pcf	(tc,float4(-1,-1,0,0));
}


#ifdef SM_MINMAX

//////////////////////////////////////////////////////////////////////////////////////////
// hardware + PCF
//////////////////////////////////////////////////////////////////////////////////////////

float shadow_dx10_1( float4 tc, float2 tcJ, float2 pos2d )
{
   return shadow( tc );
}

float shadow_dx10_1_sunshafts( float4 tc, float2 pos2d )
{
   float3 t         = tc.xyz / tc.w;
   float minmax     = s_smap_minmax.SampleLevel( smp_nofilter, t.xy, 0 ).x;
   bool   umbra     = ( ( minmax.x < 0 ) && ( t.z > -minmax.x ) );

   [branch] if( umbra )
   {
      return 0.0;
   }
   else
   {
      return shadow_hw( tc );
   }
}

float shadow_dx10_1_sunshafts_projected(float3 tc)
{
   float minmax = s_smap_minmax.SampleLevel(smp_nofilter, tc.xy, 0).x;
   bool umbra = (minmax < 0) && (tc.z > -minmax);

   [branch] if (umbra)
      return 0.0;

   return shadow_hw_projected(tc);
}

#endif


//////////////////////////////////////////////////////////////////////////////////////////
// testbed

//uniform sampler2D	jitter0;
//uniform sampler2D	jitter1;
float 	shadowtest 	(float4 tc, float4 tcJ)				// jittered sampling
{
	float4	r;

	const 	float 	scale 	= (2.7f/float(SMAP_size));

//	float4	J0 	= tex2Dproj	(jitter0,tcJ)*scale;
//	float4	J1 	= tex2Dproj	(jitter1,tcJ)*scale;
	tcJ.xy		/=	tcJ.w;
	float4	J0 	= jitter0.Sample( smp_jitter, tcJ.xy )*scale;
	float4	J1 	= jitter1.Sample( smp_jitter, tcJ.xy )*scale;

		r.x 	= test 	(tc,J0.xy).x;
		r.y 	= test 	(tc,J0.wz).y;
		r.z		= test	(tc,J1.xy).z;
		r.w		= test	(tc,J1.wz).x;

	return	dot(r,1.h/4.h);
}

float 	shadow_rain 	(float4 tc, float2 tcJ)			// jittered sampling
{
#ifdef SM_5
	tc.xyz /= tc.w;

	const float scale = (4.0f / float(SMAP_size));
	const float4 jitter = jitter0.Sample(smp_linear, tcJ) * scale;
	const float4 first = s_smap.GatherCmpRed(smp_smap, SMAP_TC(tc.xy + jitter.xy), tc.z);
	const float4 second = s_smap.GatherCmpRed(smp_smap, SMAP_TC(tc.xy + jitter.wz), tc.z);

	return dot(first + second, 1.0h / 8.0h);
#else
	float4	r;

	const 	float 	scale 	= (4.0f/float(SMAP_size));
//	float4	J0 	= jitter0.Sample( smp_jitter, tcJ )*scale;
//	float4	J1 	= jitter1.Sample( smp_jitter, tcJ )*scale;
	float4	J0 	= jitter0.Sample( smp_linear, tcJ )*scale;
	float4	J1 	= jitter1.Sample( smp_linear, tcJ )*scale;

	r.x 	= test 	(tc,J0.xy).x;
	r.y 	= test 	(tc,J0.wz).y;
	r.z		= test	(tc,J1.xy).z;
	r.w		= test	(tc,J1.wz).x;

//	float4	J0 	= jitterMipped.Sample( smp_base, tcJ )*scale;

//	r.x 	= test 	(tc,J0.xy).x;
//	r.y 	= test 	(tc,J0.wz).y;
//	r.z		= test	(tc,J0.yz).z;
//	r.w		= test	(tc,J0.xw).x;

	return	dot(r,1.h/4.h);
#endif
}

//////////////////////////////////////////////////////////////////////////////////////////
#ifdef  USE_SUNMASK
float3x4 m_sunmask;	// ortho-projection (historically; bound as view->world on this build)

// [DA] ТЕНИ ОБЛАКОВ ВОЗВРАЩЕНЫ. sunmask - родной механизм облачных теней X-Ray: в оригинале
// сюда проецировалась облачная маска через s_lmap.w, но на DX11 в сан-пассах под s_lmap
// живёт белая заглушка - маска молча стала единицей, и тени облаков исчезли («в старых
// директах облака лучше, добавляют динамики на локах» - ровно про это). Вместо потерянной
// текстурной маски - процедурное поле теней: два слоя периодического шума (решётка замкнута
// по 64 ячейкам - те же гарантии точности, что у поля порывов), едущее по ветру НА ОБЛАЧНОЙ
// СКОРОСТИ (биндер cl_da_cloud_shadow: xy = снос, z = плотность от облачности погоды,
// w = 1/размер ячейки). Плотность 0 (чистое небо) отсекает всю ветку.
uniform float4 da_cloud_shadow;
#include "da_clouds.h"

float da_csh_hash( float2 i )
{
	float2 p = fmod( i + 4096.0f, 64.0f );
	p = frac( p * float2(127.1f, 311.7f) );
	p += dot( p, p + 34.23f );
	return frac( p.x * p.y );
}

float da_csh_noise( float2 p )
{
	const float2 i = floor( p );
	float2 f = p - i;
	f = f * f * (3.0f - 2.0f * f);
	const float a = da_csh_hash( i );
	const float b = da_csh_hash( i + float2(1.0f, 0.0f) );
	const float c = da_csh_hash( i + float2(0.0f, 1.0f) );
	const float d = da_csh_hash( i + float2(1.0f, 1.0f) );
	return lerp( lerp(a, b, f.x), lerp(c, d, f.x), f.y );
}

float sunmask( float4 P )
{
	// [DA] The receiver's world position, up the sun ray to the deck plane, into the same
	// coverage field the visible deck is drawn from (da_clouds.h): the shadow on the ground
	// is the shadow of the cloud overhead. m_sunmask is bound as view->world by every sun
	// pass (da_cloud_shadow_xform).
	[branch] if ( da_cloud_params2.w < 0.003f )
		return 1.0f;
	const float3 Pw = mul( m_sunmask, P ).xyz;
	return da_cloud_transmittance( s_lmap, Pw );
}
#else
float sunmask( float4 P ) { return 1.h; }		//
#endif
//////////////////////////////////////////////////////////////////////////////////////////
uniform float4x4	m_shadow;

#endif
