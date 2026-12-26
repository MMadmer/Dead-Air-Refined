#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a draw of a moving object says of itself (Render/DrawRecord.h). The vertex shaders of the models in the
// G-buffer and in the shadow maps take it by the draw's index, not from the constants of the draw: draws that differ
// in nothing else go out as one call. The names stay those of the constants. Included after common.h; main takes
// DA_DRAW_INPUT and calls da_draw_begin( DA_DRAW ) before anything else.
// A call that draws instances (Render/MeshCloud.h) has w of the table set: the record is then the view's, with the address of the instances.
// DA_DRAW_PLACE: the short record of a shader that reads m_WVP alone.
#ifndef DA_DRAW_RECORD_H
#define DA_DRAW_RECORD_H

// xy the address of the first draw's record, z the bytes from one draw's to the next.
#ifdef DA_DRAW_PLACE
cbuffer da_draw_places_table
{
	uniform uint4	da_draw_places;
}
#define DA_DRAW_TABLE	da_draw_places
#else
cbuffer da_draw_records_table
{
	uniform uint4	da_draw_records;
}
#define DA_DRAW_TABLE	da_draw_records
#endif

// The layer counts the draws of a call by the base instance where the device has no multi draw.
#define DA_DRAW_INPUT	[[vk::builtin("DrawIndex")]] uint da_draw : DADRAW, [[vk::builtin("BaseInstance")]] uint da_draw_first : DADRAWFIRST, uint da_instance : SV_InstanceID
#define DA_DRAW			da_draw + da_draw_first, da_instance

float4 da_draw_row( uint64_t record, uint row )
{
	return vk::RawBufferLoad<float4>( record + row * 16u, 16 );
}

float3x4 da_draw_rows3( uint64_t record, uint row )
{
	return float3x4( da_draw_row( record, row ), da_draw_row( record, row + 1u ), da_draw_row( record, row + 2u ) );
}

float4x4 da_draw_rows4( uint64_t record, uint row )
{
	return float4x4( da_draw_row( record, row ), da_draw_row( record, row + 1u ), da_draw_row( record, row + 2u ),
		da_draw_row( record, row + 3u ) );
}

static float4x4	da_draw_WVP;
#ifndef DA_DRAW_PLACE
static float3x4	da_draw_WV;
static float3x4	da_draw_W;
static float4x4	da_draw_WVP_nojit;
static float4x4	da_draw_WVP_prev;
static float4	da_draw_material;
static float4	da_draw_hemi_pos;
static float4	da_draw_hemi_neg;
#endif

float3x4 da_draw_both( float3x4 a, float3x4 b )
{
	return mul( a, float4x4( b, float4( 0.0f, 0.0f, 0.0f, 1.0f ) ) );
}

float4x4 da_draw_both( float4x4 a, float3x4 b )
{
	return mul( a, float4x4( b, float4( 0.0f, 0.0f, 0.0f, 1.0f ) ) );
}

// R_draws::bind_instances, MeshInstance.
void da_draw_of_instance( uint64_t view, uint number )
{
	const uint4 instances = asuint( da_draw_row( view, 18u ) );
	const uint64_t at = ( uint64_t( instances.y ) << 32 ) + instances.x + number * instances.z;
	const float3x4 part = da_draw_rows3( view, 15u ), world = da_draw_both( da_draw_rows3( at, 0u ), part );
	da_draw_WVP = da_draw_both( da_draw_rows4( view, 0u ), world );
#ifndef DA_DRAW_PLACE
	da_draw_W = world;
	da_draw_WV = da_draw_both( da_draw_rows3( view, 4u ), world );
	da_draw_WVP_nojit = da_draw_both( da_draw_rows4( view, 7u ), world );
	da_draw_WVP_prev = da_draw_both( da_draw_rows4( view, 11u ), da_draw_both( da_draw_rows3( at, 3u ), part ) );
	const uint4 light = asuint( da_draw_row( at, 6u ) );
	const float4 to = unpack_u8u32( light.x ) / 255.0f, from = unpack_u8u32( light.y ) / 255.0f;
	da_draw_hemi_pos = float4( to.xyz, 0.0f );
	da_draw_hemi_neg = float4( from.xyz, 0.0f );
	da_draw_material = float4( to.w, from.w, float( light.z & 0xffu ) / 255.0f, da_draw_row( view, 19u ).x );
#endif
}

void da_draw_begin( uint draw, uint instance )
{
	const uint64_t record = ( uint64_t( DA_DRAW_TABLE.y ) << 32 ) + DA_DRAW_TABLE.x + draw * DA_DRAW_TABLE.z;
	[branch] if ( DA_DRAW_TABLE.w != 0u )
	{
		da_draw_of_instance( record, instance );
		return;
	}
	da_draw_WVP = da_draw_rows4( record, 0u );
#ifndef DA_DRAW_PLACE
	da_draw_WV = da_draw_rows3( record, 4u );
	da_draw_W = da_draw_rows3( record, 7u );
	da_draw_WVP_nojit = da_draw_rows4( record, 10u );
	da_draw_WVP_prev = da_draw_rows4( record, 14u );
	da_draw_material = da_draw_row( record, 18u );
	da_draw_hemi_pos = da_draw_row( record, 19u );
	da_draw_hemi_neg = da_draw_row( record, 20u );
#endif
}

#define m_WVP					da_draw_WVP
#ifndef DA_DRAW_PLACE
#define m_WV					da_draw_WV
#define m_W						da_draw_W
#define m_WVP_nojit				da_draw_WVP_nojit
#define m_WVP_prev				da_draw_WVP_prev
#define L_material				da_draw_material
#define hemi_cube_pos_faces		da_draw_hemi_pos
#define hemi_cube_neg_faces		da_draw_hemi_neg
#endif

#endif // DA_DRAW_RECORD_H
