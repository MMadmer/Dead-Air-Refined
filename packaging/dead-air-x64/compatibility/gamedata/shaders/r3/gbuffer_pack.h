#pragma hlsl 2021
#ifndef	gbuffer_pack_h_included
#define	gbuffer_pack_h_included

// The G-buffer's bit packing: pure functions with no resources, shared by the engine's shaders (through
// common_functions.h) and the ray tracing passes (rt/).

// Material codes 27-31 above the stock range: two-sided foliage (the blade grass) and snow. Pass the
// mtl through da_mtl_from_code / da_pack_foliage_mtl; never re-pack a .w read back as a float.
#include "da_material_codes.h"

#define USABLE_BIT_1                uint(0x00002000)
#define USABLE_BIT_2                uint(0x00004000)
#define USABLE_BIT_3                uint(0x00008000)
#define USABLE_BIT_4                uint(0x00010000)
#define USABLE_BIT_5                uint(0x00020000)
#define USABLE_BIT_6                uint(0x00040000)
#define USABLE_BIT_7                uint(0x00080000)
#define USABLE_BIT_8                uint(0x00100000)
#define USABLE_BIT_9                uint(0x00200000)
#define USABLE_BIT_10               uint(0x00400000)
#define USABLE_BIT_11               uint(0x00800000)   // At least two of those four bit flags must be mutually exclusive (i.e. all 4 bits must not be set together)
#define USABLE_BIT_12               uint(0x01000000)   // This is because setting 0x47800000 sets all 5 FP16 exponent bits to 1 which means infinity
#define USABLE_BIT_13               uint(0x02000000)   // This will be translated to a +/-MAX_FLOAT in the FP16 render target (0xFBFF/0x7BFF), overwriting the
#define USABLE_BIT_14               uint(0x04000000)   // mantissa bits where other bit flags are stored.
#define USABLE_BIT_15               uint(0x80000000)
#define MUST_BE_SET                 uint(0x40000000)   // This flag *must* be stored in the floating-point representation of the bit flag to store

// The view space normal, octahedral: the sphere's half that faces the camera (z < 0) fills the inner diamond of the square
// with its pole in the middle, where a half float is the finest, and the far half folds into the corners. A cleared
// pixel reads as facing the camera. The length of the normal does not matter; the unpack returns a unit one.
float2 gbuf_pack_normal( float3 norm )
{
	norm.xy /= max( abs( norm.x ) + abs( norm.y ) + abs( norm.z ), 1e-6f );
	const float2 side = float2( norm.x < 0.0f ? -1.0f : 1.0f, norm.y < 0.0f ? -1.0f : 1.0f );
	return norm.z > 0.0f ? ( 1.0f - abs( norm.yx ) ) * side : norm.xy;
}

float3 gbuf_unpack_normal( float2 norm )
{
	float3 res = float3( norm, abs( norm.x ) + abs( norm.y ) - 1.0f );
	const float fold = saturate( res.z );
	res.x += res.x < 0.0f ? fold : -fold;
	res.y += res.y < 0.0f ? fold : -fold;
	return normalize( res );
}

// The z of four packed normals at once: their first and second components as two gathers return them.
float4 gbuf_unpack_normal_z( float4 norm_x, float4 norm_y )
{
	const float4 z = abs( norm_x ) + abs( norm_y ) - 1.0f;
	const float4 fold = saturate( z );
	const float4 x = abs( norm_x ) - fold, y = abs( norm_y ) - fold;
	return z / sqrt( x * x + y * y + z * z );
}

// Raised by deffer_impl_flat for the pixels its puddle mask covers - rain puddles live on the
// static ground only. The puddle reflection pass reads the flag back and leaves every other
// pixel alone: a grass blade or a leaf card whose XZ falls on a puddle is not water, however
// level the depth around it looks from afar.
static uint da_gbuf_ground = 0u;

// Raised by a shader of a material set (da_pbr.h): da_gbuf_set on its every pixel, da_gbuf_metal on a metal one. Bit 25
// is the fifth bit of the material code, which bit 31 carries as well (the unpack reads it there), and bit 26 the guard
// below, which keeps the FP16 exponent off its all-ones value: every other writer stores bit 25 as bit 31 and bit 26
// exactly when bit 25 is clear. A set writes a code under 16 (bit 31 clear) and no guard, its metal in bit 25: the
// word of a set is the one with bits 26 and 31 both clear, whatever its code, and never an infinity. A blend between
// metal and not is dithered by the writer.
static uint da_gbuf_set = 0u;
static uint da_gbuf_metal = 0u;

float gbuf_pack_hemi_mtl( float hemi, float mtl )
{
   uint packed_mtl = uint( ( mtl / 1.333333333 ) * 31.0 );
	// hemi keeps seven bits (steps of 1/127 - an occlusion term never showed the eighth); bit 13,
	// the low FP16 mantissa bit, carries the ground flag.
	uint packed = ( MUST_BE_SET + ( uint( saturate(hemi) * 127.9 ) << 14 ) + ( ( packed_mtl & uint( 31 ) ) << 21 )
		+ ( da_gbuf_ground != 0u ? USABLE_BIT_1 : 0u ) );
	if( da_gbuf_set != 0u )
		packed |= da_gbuf_metal != 0u ? USABLE_BIT_13 : 0u;
	else
   if( ( packed & USABLE_BIT_13 ) == 0 )
      packed |= USABLE_BIT_14;

   if( packed_mtl & uint( 16 ) )
      packed |= USABLE_BIT_15;

   return asfloat( packed );
}

float gbuf_unpack_hemi( float mtl_hemi )
{
	return float( ( asuint( mtl_hemi ) >> 14 ) & uint(127) ) * (1.0/127.0);
}

float gbuf_unpack_ground( float mtl_hemi )
{
	return ( asuint( mtl_hemi ) & USABLE_BIT_1 ) != 0u ? 1.0 : 0.0;
}

// A word of a material set: the bit every word has, with neither the guard nor the code's fifth bit (see above). A
// cleared pixel has none of the three.
float gbuf_unpack_set( float mtl_hemi )
{
	return ( asuint( mtl_hemi ) & ( MUST_BE_SET | USABLE_BIT_14 | USABLE_BIT_15 ) ) == MUST_BE_SET ? 1.0 : 0.0;
}

// The metal of a set's pixel (only a set's: on another word bit 25 is its code's fifth bit).

float gbuf_unpack_metal( float mtl_hemi )
{
	return ( asuint( mtl_hemi ) & USABLE_BIT_13 ) != 0u ? 1.0 : 0.0;
}

float gbuf_unpack_mtl( float mtl_hemi )
{
   uint packed       = asuint( mtl_hemi );
   uint packed_hemi  = ( ( packed >> 21 ) & uint(15) ) + ( ( packed & USABLE_BIT_15 ) == 0 ? 0 : 16 );
   return float( packed_hemi ) * (1.0/31.0) * 1.333333333;
}

#endif	//	gbuffer_pack_h_included
