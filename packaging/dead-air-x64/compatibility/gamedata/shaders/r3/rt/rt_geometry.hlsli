#pragma hlsl 2021
#ifndef	rt_geometry_hlsli_included
#define	rt_geometry_hlsli_included

// What a ray hit: the geometry and instance records the scene writes (da_rt_scene.cpp,
// DaRtGeometryRecord / DaRtInstanceRecord), the vertex decode of the engine's vertex formats and the
// alpha test of cut-out surfaces.

#include "rt_common.hlsli"

// One mesh of a bottom-level structure, 32 bytes. Indexed by InstanceID() + GeometryIndex(); an
// InstanceID with RT_INSTANCE_DYNAMIC set reads the per-frame table.
struct RtGeometry
{
	uint	vb;			// bindless raw buffer of the vertices
	uint	vb_offset;	// byte offset of vertex 0
	uint	ib;			// bindless raw buffer of the indices, 16-bit or RT_GEOM_INDEX32
	uint	ib_offset;	// byte offset of the first index
	uint	layout;		// stride | normal offset << 8 | texcoord offset << 16 | texcoord kind << 24 | normal kind << 28
	uint	layout2;	// tangent offset | binormal offset << 8 (255 = none); a crown's: its leaves' records, a bindless buffer
	uint	albedo;		// texture: static-range index, or absolute with RT_GEOM_ABSOLUTE; ~0 = none; a crown's: its first record
	uint	flags;		// RT_GEOM_*
};

// One instance of the acceleration structure, 16 bytes, by InstanceIndex(): below the static count
// the level's table, above it the per-frame table.
struct RtInstance
{
	float	root_y;		// a tree's root height (the trunk rule of the occlusion rays)
	float	hemi_scale;	// hemisphere light: vertex value * scale + bias
	float	hemi_bias;
	uint	flags;		// RT_INST_*
};

#define RT_INSTANCE_DYNAMIC		0x800000u	// InstanceID bit: the geometry record is in the per-frame table

#define RT_INSTANCE_STILL		0x400000u	// with it: what the record is of never moves (the voxel terrain)

#define RT_GEOM_ALPHA			0x1u		// alpha-tested against the albedo's alpha
#define RT_GEOM_EMISSIVE		0x2u		// self-lit (lamps, screens)
#define RT_GEOM_ABSOLUTE		0x4u		// albedo is an absolute bindless index
#define RT_GEOM_INDEX32			0x8u

#define RT_INST_TRUNK			0x1u		// accepted by occlusion rays only near the root
#define RT_INST_TREE			0x2u		// hemisphere from c_scale / c_bias
#define RT_INST_PLANT			0x4u		// a tree or a bush as drawn: bits 8..15 its species' row of the tables + 1, 16..23
											// its own days early or late (signed), 24..27 its spring lead, 28..31 its youth
#define RT_INST_RED				0x8u		// a Red Forest pine: its red needles stay on all year
#define RT_INST_DEAD			0x10u

#define RT_TC_NONE				0u
#define RT_TC_SHORT2_FRAC		1u			// level: ( s + T.w, B.w ) * 32 / 32768
#define RT_TC_SHORT4_TREE		2u			// multiple-use models: s * 1 / 2048
#define RT_TC_FLOAT2			3u
#define RT_TC_SHORT2			4u			// s * 32 / 32768
#define RT_N_NONE				0u
#define RT_N_COLOR				1u			// D3DCOLOR, bgra, bx2; alpha = hemisphere
#define RT_N_FLOAT3				2u
#define RT_N_UNORM10			3u			// ten bits an axis, z in the lowest (a skeleton's vertices)
#define RT_N_VOXEL				4u			// a vertex of the voxel terrain as a whole (da_voxel_vs.h)
#define RT_N_LEAF				5u			// of a plant's foliage, as a whole too (da_tree_mesh_vs.h tree_mesh_leaf_load)
#define RT_N_WOOD				6u			// of a plant's wood (tree_mesh_load)
#define RT_N_REED				7u			// of a clump of reeds (da_reeds_rays.cpp), as a whole too

// The tables by device address (rt_addresses: geometry, instances, their per-frame tables).
RtGeometry rt_geometry_load( uint64_t address )
{
	const uint4 a = vk::RawBufferLoad<uint4>( address, 16 );
	const uint4 b = vk::RawBufferLoad<uint4>( address + 16u, 16 );
	RtGeometry g;
	g.vb = a.x;
	g.vb_offset = a.y;
	g.ib = a.z;
	g.ib_offset = a.w;
	g.layout = b.x;
	g.layout2 = b.y;
	g.albedo = b.z;
	g.flags = b.w;
	return g;
}

RtInstance rt_instance_load( uint64_t address )
{
	const uint4 a = vk::RawBufferLoad<uint4>( address, 16 );
	RtInstance i;
	i.root_y = asfloat( a.x );
	i.hemi_scale = asfloat( a.y );
	i.hemi_bias = asfloat( a.z );
	i.flags = a.w;
	return i;
}

RtGeometry rt_geometry_of( uint instance_id, uint geometry_index )
{
	[branch] if ( instance_id & RT_INSTANCE_DYNAMIC )
		return rt_geometry_load( rt_addresses.table[ 2 ] + uint64_t( ( instance_id & ~( RT_INSTANCE_DYNAMIC | RT_INSTANCE_STILL ) ) + geometry_index ) * 32u );
	return rt_geometry_load( rt_addresses.table[ 0 ] + uint64_t( instance_id + geometry_index ) * 32u );
}

RtInstance rt_instance_of( uint instance_index, RtView v )
{
	[branch] if ( instance_index >= v.scene.x )
		return rt_instance_load( rt_addresses.table[ 3 ] + uint64_t( instance_index - v.scene.x ) * 16u );
	return rt_instance_load( rt_addresses.table[ 1 ] + uint64_t( instance_index ) * 16u );
}

uint rt_texture_index( RtGeometry g, RtView v )
{
	if ( g.albedo == 0xFFFFFFFFu )
		return 0xFFFFFFFFu;
	return ( g.flags & RT_GEOM_ABSOLUTE ) ? g.albedo : v.scene.y + g.albedo;
}

// ---- vertices --------------------------------------------------------------------------------

uint rt_load_u16( ByteAddressBuffer b, uint offset )
{
	const uint w = b.Load( offset & ~3u );
	return ( offset & 2u ) ? ( w >> 16 ) : ( w & 0xFFFFu );
}

uint3 rt_triangle( RtGeometry g, uint primitive )
{
	ByteAddressBuffer ib = rt_buffers[ NonUniformResourceIndex( g.ib ) ];
	[branch] if ( g.flags & RT_GEOM_INDEX32 )
		return ib.Load3( g.ib_offset + primitive * 12u );
	const uint o = g.ib_offset + primitive * 6u;
	return uint3( rt_load_u16( ib, o ), rt_load_u16( ib, o + 2u ), rt_load_u16( ib, o + 4u ) );
}

int2 rt_short2( uint w )
{
	return int2( int( w << 16 ) >> 16, int( w ) >> 16 );
}

struct RtVertex
{
	float3	position;
	float3	normal;
	float2	tc;
	float	hemi;
};

bool rt_is_voxel( RtGeometry g )
{
	return ( g.layout >> 28 ) == RT_N_VOXEL;
}

float3 rt_oct( float2 e )
{
	float3 n = float3( e.x, 1.0f - abs( e.x ) - abs( e.y ), e.y );
	[flatten] if ( n.y < 0.0f )
		n.xz = ( 1.0f - abs( n.zx ) ) * float2( n.x >= 0.0f ? 1.0f : -1.0f, n.z >= 0.0f ? 1.0f : -1.0f );
	return normalize( n );
}

RtVertex rt_vertex( RtGeometry g, uint index )
{
	ByteAddressBuffer vb = rt_buffers[ NonUniformResourceIndex( g.vb ) ];
	const uint stride = g.layout & 0xFFu;
	const uint base = g.vb_offset + index * stride;
	const uint n_off = ( g.layout >> 8 ) & 0xFFu;
	const uint tc_off = ( g.layout >> 16 ) & 0xFFu;
	const uint tc_kind = ( g.layout >> 24 ) & 0xFu;
	const uint n_kind = ( g.layout >> 28 ) & 0xFu;

	RtVertex o;
	[branch] if ( n_kind == RT_N_VOXEL )
	{
		// Positions as the structure takes them, snorm16; the open share of the sky; the normal's two bytes; the
		// material: its own, 255 where the surface's map says it.
		const uint4 w = vb.Load4( base );
		const uint2 w2 = vb.Load2( base + 16u );
		o.position = float3( int3( int( w.x ) << 16, int( w.x ), int( w.y ) << 16 ) >> 16 ) * ( 1.0f / 32767.0f );
		o.normal = rt_oct( float2( int2( int( w2.x ) << 24, int( w2.x ) << 16 ) >> 24 ) * ( 1.0f / 127.0f ) );
		o.hemi = float( ( w.y >> 16 ) & 0xFFu ) * ( 1.0f / 255.0f );
		o.tc = float2( float( ( w2.y >> ( ( w.w >> 16 ) * 8u ) ) & 0xFFu ), 0.0f );
		return o;
	}
	o.position = asfloat( vb.Load3( base ) );
	o.normal = float3( 0.0f, 1.0f, 0.0f );
	o.hemi = 1.0f;
	o.tc = 0.0f;

	// (tc: the place along the blade, what blade it is; hemi: the height in the canopy.)
	[branch] if ( n_kind == RT_N_REED )
	{
		const uint2 w = vb.Load2( base + 12u );
		o.normal = rt_oct( float2( rt_short2( w.x ) ) * ( 1.0f / 32767.0f ) );
		o.tc = float2( float( ( w.y >> 16 ) & 0xFFu ) * ( 1.0f / 255.0f ), float( w.y & 0xFFFFu ) );
		o.hemi = float( w.y >> 24 ) * ( 1.0f / 255.0f );
		return o;
	}

	// (tc: the leaf's orders of coming out and falling; hemi: its light, the wood's occlusion.)
	[branch] if ( n_kind >= RT_N_LEAF )
	{
		const uint4 w = vb.Load4( base + 16u );
		const bool leaf = n_kind == RT_N_LEAF;
		o.normal = rt_oct( float2( rt_short2( leaf ? w.x : w.y ) ) * ( 1.0f / 32767.0f ) );
		uint3 b = uint3( 0u, 0u, w.x >> 16 );
		[branch] if ( leaf )
			b = rt_buffers[ NonUniformResourceIndex( g.layout2 ) ].Load( w.w * 32u + 16u ) >> uint3( 0u, 8u, 16u );
		const float3 u = float3( b & 0xFFu ) * ( 1.0f / 255.0f );
		o.tc = u.xy;
		o.hemi = u.z;
		return o;
	}

	[branch] if ( n_kind == RT_N_COLOR )
	{
		const uint c = vb.Load( base + n_off );
		o.normal = float3( ( c >> 16 ) & 0xFFu, ( c >> 8 ) & 0xFFu, c & 0xFFu ) * ( 2.0f / 255.0f ) - 1.0f;
		o.hemi = float( c >> 24 ) * ( 1.0f / 255.0f );
	}
	else if ( n_kind == RT_N_FLOAT3 )
		o.normal = asfloat( vb.Load3( base + n_off ) );
	else if ( n_kind == RT_N_UNORM10 )
	{
		const uint c = vb.Load( base + n_off );
		o.normal = float3( ( c >> 20 ) & 0x3FFu, ( c >> 10 ) & 0x3FFu, c & 0x3FFu ) * ( 2.0f / 1023.0f ) - 1.0f;
	}

	[branch] if ( tc_kind == RT_TC_SHORT2_FRAC )
	{
		const float2 s = float2( rt_short2( vb.Load( base + tc_off ) ) );
		const uint t_off = g.layout2 & 0xFFu;
		const uint b_off = ( g.layout2 >> 8 ) & 0xFFu;
		const float du = t_off != 0xFFu ? float( vb.Load( base + t_off ) >> 24 ) * ( 1.0f / 255.0f ) : 0.0f;
		const float dv = b_off != 0xFFu ? float( vb.Load( base + b_off ) >> 24 ) * ( 1.0f / 255.0f ) : 0.0f;
		o.tc = ( s + float2( du, dv ) ) * ( 32.0f / 32768.0f );
	}
	else if ( tc_kind == RT_TC_SHORT4_TREE )
		o.tc = float2( rt_short2( vb.Load( base + tc_off ) ) ) * ( 1.0f / 2048.0f );
	else if ( tc_kind == RT_TC_FLOAT2 )
		o.tc = asfloat( vb.Load2( base + tc_off ) );
	else if ( tc_kind == RT_TC_SHORT2 )
		o.tc = float2( rt_short2( vb.Load( base + tc_off ) ) ) * ( 32.0f / 32768.0f );
	return o;
}

float3 rt_bary3( float2 bary )
{
	return float3( 1.0f - bary.x - bary.y, bary.x, bary.y );
}

struct RtTriangle
{
	RtVertex	v0, v1, v2;
};

RtTriangle rt_fetch( RtGeometry g, uint primitive )
{
	const uint3 i = rt_triangle( g, primitive );
	RtTriangle t;
	t.v0 = rt_vertex( g, i.x );
	t.v1 = rt_vertex( g, i.y );
	t.v2 = rt_vertex( g, i.z );
	return t;
}

// ---- texture level of detail (ray cones) ------------------------------------------------------

// The mip a cone of spread `cone_w` metres at the hit covers on this triangle's texture.
float rt_cone_lod( RtTriangle t, float3x4 o2w, float cone_w, uint2 tex_size )
{
	const float3 e1 = mul( (float3x3)o2w, t.v1.position - t.v0.position );
	const float3 e2 = mul( (float3x3)o2w, t.v2.position - t.v0.position );
	const float world_area = length( cross( e1, e2 ) );
	const float2 u1 = t.v1.tc - t.v0.tc;
	const float2 u2 = t.v2.tc - t.v0.tc;
	const float uv_area = abs( u1.x * u2.y - u1.y * u2.x ) * float( tex_size.x ) * float( tex_size.y );
	const float texels_per_metre = sqrt( uv_area / max( world_area, 1e-8f ) );
	return max( log2( max( cone_w * texels_per_metre, 1e-6f ) ), 0.0f );
}

// ---- the voxel terrain ------------------------------------------------------------------------
// What a hit of it is made of (r3\da_voxel.ps in short): the corner's own material below the topmost surface, else the
// map's at the hit; the slope's one on a steep face; mapped from the side the face looks to most. The palette has 32
// bytes a material (the textures' bindless slots, the slope's material; 1 / the metres of a repeat), then the maps'
// place: the corner's x and z, columns a metre.
#define RT_VOXEL_MATERIALS		32u

float3 rt_voxel_albedo( RtGeometry g, RtTriangle t, float2 bary, float3x4 o2w, float cone_w )
{
	ByteAddressBuffer palette = rt_buffers[ NonUniformResourceIndex( g.layout2 ) ];
	const float3 w = rt_bary3( bary );
	const float3 p = mul( o2w, float4( t.v0.position * w.x + t.v1.position * w.y + t.v2.position * w.z, 1.0f ) );
	const float3 n = abs( normalize( t.v0.normal * w.x + t.v1.normal * w.y + t.v2.normal * w.z ) );
	uint id = uint( w.x >= max( w.y, w.z ) ? t.v0.tc.x : w.y >= w.z ? t.v1.tc.x : t.v2.tc.x );
	[branch] if ( id == 255u )
	{
		const float3 place = asfloat( palette.Load3( RT_VOXEL_MATERIALS * 32u ) );
		uint mw, mh, mips;
		rt_textures[ NonUniformResourceIndex( g.albedo ) ].GetDimensions( 0, mw, mh, mips );
		const int2 at = clamp( int2( floor( ( p.xz - place.xy ) * place.z + 0.5f ) ), 0, int2( mw, mh ) - 1 );
		id = uint( rt_textures[ NonUniformResourceIndex( g.albedo ) ].Load( int3( at, 0 ) ).r * 255.0f + 0.5f );
	}
	id = min( id, RT_VOXEL_MATERIALS - 1u );
	[branch] if ( n.y < 0.55f )
		id = palette.Load( id * 32u + 12u );
	const uint tex = palette.Load( id * 32u );
	[branch] if ( tex == 0xFFFFFFFFu )
		return 0.5f;
	const float tile = asfloat( palette.Load( id * 32u + 16u ) );
	const float2 uv = tile * ( n.y >= 0.6f || n.y >= max( n.x, n.z ) ? p.xz : n.x > n.z ? float2( p.z, -p.y ) : float2( p.x, -p.y ) );
	uint tw, th, levels;
	rt_textures[ NonUniformResourceIndex( tex ) ].GetDimensions( 0, tw, th, levels );
	const float lod = clamp( log2( max( cone_w * tile * float( max( tw, th ) ), 1e-6f ) ), 0.0f, float( levels ) - 1.0f );
	return rt_textures[ NonUniformResourceIndex( tex ) ].SampleLevel( rt_linear_wrap, uv, lod ).rgb;
}

// ---- the trees and the bushes ---------------------------------------------------------------
// The plants as they are drawn (da_trees.cpp, r3\da_tree_mesh_leaf_vs.h): each leaf comes out, colours and falls by its
// own orders on its species' day (da_veg_rt_tables: the tables of r3\da_shrub_common.h shrub_prof, shrub_seas). A leaf is
// the oval inside its triangle, the wood wears its species' mean bark.

bool rt_is_plant( RtGeometry g )
{
	return ( g.layout >> 28 ) >= RT_N_LEAF;
}

float4 rt_veg_t4( RtView v, uint f4 )
{
	return asfloat( rt_buffers[ NonUniformResourceIndex( v.veg.x ) ].Load4( f4 * 16u ) );
}

float4 rt_veg_seas( RtInstance inst, RtView v, uint r )
{
	return rt_veg_t4( v, v.veg.y + ( ( ( inst.flags >> 8 ) & 0xFFu ) - 1u ) * ( v.veg.z & 0xFFFFu ) + r );
}

float4 rt_veg_prof( RtInstance inst, RtView v, uint r )
{
	return rt_veg_t4( v, ( ( ( inst.flags >> 8 ) & 0xFFu ) - 1u ) * ( v.veg.z >> 16 ) + r );
}

// The species' season row 0 as the plant has it (shrub_seas_lead).
float4 rt_veg_season( RtInstance inst, RtView v )
{
	const float4 K0 = rt_veg_seas( inst, v, 0u );
	const uint lead = ( inst.flags >> 24 ) & 0xFu;
	[branch] if ( lead == 0u )
		return K0;
	const float3 ahead = float3( rt_veg_seas( inst, v, 3u ).w, rt_veg_seas( inst, v, 4u ).w, rt_veg_seas( inst, v, 5u ).w );
	const float k = float( lead ) * ( 1.0f / 15.0f );
	return float4( lerp( K0.xy, ahead.xy, k ), K0.z, lerp( K0.w, ahead.z, k ) );
}

// A leaf's day (shrub_leaf_fate_of, shrub_leaf_grow). Keep in sync with r3\da_shrub_leaf_vs.h.
struct RtLeaf
{
	float	rank, fall;	// its orders, by the plant's own days
	float	grown;		// its size over a grown leaf's; 0 none
	bool	withered;
};

RtLeaf rt_leaf_day( RtInstance inst, RtView v, float4 K0, float a, float b )
{
	RtLeaf l;
	const float early = float( int( inst.flags << 8 ) >> 24 ) * ( 1.0f / ( 127.0f * 120.0f ) ) * rt_veg_prof( inst, v, 7u ).x;
	l.rank = clamp( a - early, 0.025f, 0.975f );
	l.fall = clamp( b - early * 0.5f, 0.025f, 0.975f );
	const float stay = saturate( ( l.fall - K0.w ) * 40.0f );
	const float marcescent = rt_veg_prof( inst, v, 18u ).x * lerp( 0.08f, 1.0f, float( inst.flags >> 28 ) * ( 1.0f / 15.0f ) );
	l.withered = ( inst.flags & RT_INST_RED ) != 0u || ( b > 1.0f - marcescent && ( stay < 1.0f || K0.x < 0.02f ) );
	const float expand = smoothstep( 0.0f, 0.25f, K0.x - l.rank + 0.25f * saturate( ( K0.x - 0.75f ) * 4.0f ) );
	l.grown = l.withered ? 1.0f : K0.y * lerp( 0.35f, 1.0f, expand ) * saturate( ( K0.x - l.rank ) * 40.0f ) * stay;
	return l;
}

float3 rt_veg_green( float3 c )
{
	const float y = dot( c, DA_LUMINANCE );
	return max( y + ( c - y ) * 1.08f, 0.0f );
}

// The season's colour of a leaf (shrub_leaf_colour_k), its hash h of its orders.
float3 rt_leaf_colour( RtInstance inst, RtView v, float4 K0, RtLeaf l, float lit )
{
	const float4 P2 = rt_veg_prof( inst, v, 2u ), P6 = rt_veg_prof( inst, v, 6u );
	const float h = frac( l.rank * 91.7f + l.fall * 37.3f );
	const float3 dead = rt_veg_seas( inst, v, 7u ).rgb;
	const float value = 1.0f + P2.z * ( frac( h * 13.7f ) * 2.0f - 1.0f );
	[branch] if ( l.withered )
		return dead * value;
	const float age = saturate( ( K0.x - l.rank ) * 4.0f );
	float3 c = lerp( rt_veg_seas( inst, v, 3u ).rgb, rt_veg_green( rt_veg_seas( inst, v, 4u ).rgb ), age );
	const float spread = max( rt_veg_seas( inst, v, 2u ).z, 0.02f );
	const float a = saturate( ( K0.z - l.fall * ( 1.0f - spread ) ) / spread );
	const float b_share = saturate( P6.x + P6.y * ( lit - 0.5f ) + ( frac( h * 7.31f ) - 0.5f ) * 0.6f );
	const float3 autumn = frac( h * 3.17f ) <= b_share ? rt_veg_seas( inst, v, 6u ).rgb : rt_veg_seas( inst, v, 5u ).rgb;
	c = lerp( c, autumn, smoothstep( 0.0f, 0.6f, a ) );
	c = lerp( c, dead, smoothstep( 1.0f - 0.4f * P6.w, 1.0f, a ) * P6.w ) * value;
	return max( lerp( c, c.gbr * float3( 1.0f, 1.0f, 0.9f ), P2.w * frac( h * 29.3f ) * 0.5f ), 0.0f );
}

// The light inside a crown (shrub_crown_light): x what the hemisphere's light keeps there, yzw the factor of the albedo.
float4 rt_crown_light( RtInstance inst, float4 K0, float lit, float3 leaf )
{
	const float grown = saturate( K0.y );
	const float on = ( inst.flags & RT_INST_DEAD ) ? 0.0f : saturate( K0.x ) * ( 1.0f - saturate( K0.w ) ) * grown * grown;
	const float sky = pow( max( lit, 1e-3f ), on * 1.2f );
	const float y = max( dot( leaf, DA_LUMINANCE ), 1e-4f );
	const float floor_k = 0.13f * clamp( y / 0.06f, 0.7f, 2.0f );
	const float ao = lerp( floor_k, 1.0f, sky );
	const float share = floor_k * ( 1.0f - sky ) / ao;
	const float3 f = lerp( 1.0f, min( leaf / y, 2.0f ), 0.5f * share );
	return float4( ao, f * min( y / max( dot( leaf * f, DA_LUMINANCE ), 1e-4f ), 4.0f ) );
}

// ---- the reeds ----
// The colour of the day of a blade of a clump (r3\da_grass_shape.h grass_colour, grass_head_colour), out of the grass's
// tables: 64 species of 32 profile rows, then of 9 season rows (r3\da_grass_common.h grass_prof, grass_seas). Keep in
// sync.

float4 rt_grass_prof( RtGeometry g, uint p, uint r )
{
	return asfloat( rt_buffers[ NonUniformResourceIndex( g.layout2 ) ].Load4( ( p * 32u + r ) * 16u ) );
}

float4 rt_grass_seas( RtGeometry g, uint p, uint r )
{
	return asfloat( rt_buffers[ NonUniformResourceIndex( g.layout2 ) ].Load4( ( 64u * 32u + p * 9u + r ) * 16u ) );
}

float3 rt_grass_dead_vary( float3 dead, float dv, float h )
{
	const float y0 = dot( dead, DA_LUMINANCE );
	float3 c = dead * lerp( float3( 1.1f, 0.92f, 0.75f ), float3( 0.94f, 1.04f, 1.3f ), frac( h * 53.91f ) );
	const float y = dot( c, DA_LUMINANCE );
	c = max( y + ( c - y ) * lerp( 0.7f, 1.35f, frac( h * 17.31f ) ), 0.0f ) * ( y0 / max( y, 1e-4f ) );
	return lerp( dead, c * lerp( 0.78f, 1.22f, frac( h * 71.13f ) ), dv );
}

// look: the species, the part (0 a leaf, 1 a stem's leaf, 2 a stem, 3 a head), last year's, the blade's hash.
float3 rt_reed_colour( RtGeometry g, uint look, float t )
{
	const uint p = look & 0x3Fu, part = ( look >> 6 ) & 3u;
	const bool thatch = ( look & 0x100u ) != 0u;
	const float h = ( float( look >> 9 ) + 0.5f ) * ( 1.0f / 128.0f );
	const float vb = frac( h * 37.17f ), yb = frac( h * 91.73f );
	const float4 K0 = rt_grass_seas( g, p, 0u ), K2 = rt_grass_seas( g, p, 2u );
	const float dv = rt_grass_prof( g, p, 26u ).w;
	const float3 thatch_c = rt_grass_seas( g, p, 7u ).rgb;
	[branch] if ( part == 3u )
	{
		const float stage = thatch ? 1.0f : rt_grass_seas( g, p, 1u ).w;
		float3 c = lerp( rt_grass_seas( g, p, 8u ).rgb, rt_grass_prof( g, p, 15u ).rgb, saturate( stage * 4.0f ) );
		c = lerp( c, rt_grass_prof( g, p, 16u ).rgb, saturate( stage * 4.0f - 1.0f ) );
		c = lerp( c, rt_grass_prof( g, p, 17u ).rgb, saturate( stage * 4.0f - 2.0f ) );
		c = lerp( c, rt_grass_prof( g, p, 18u ).rgb, saturate( stage * 4.0f - 3.0f ) );
		c = 0.8f * ( thatch ? lerp( c, thatch_c, 0.5f ) : c );
		c = lerp( c, rt_grass_dead_vary( c, dv, frac( h * 7.31f ) ), thatch ? 1.0f : saturate( stage * 2.0f - 1.0f ) );
		const float male = rt_grass_prof( g, p, 19u ).w * smoothstep( 0.56f, 0.6f, t );
		return lerp( c, lerp( float3( 0.42f, 0.33f, 0.12f ), float3( 0.17f, 0.14f, 0.1f ), smoothstep( 0.45f, 0.65f, stage ) ), male );
	}
	const float aged = saturate( ( 1.0f - K0.z - ( 0.15f + 0.7f * lerp( h, 0.5f, 0.3f ) ) ) / 0.15f + 0.5f );
	const float tip_dry = K2.x * lerp( 0.2f, 2.6f, yb * yb );
	const float sen = thatch ? 1.0f : saturate( aged * 1.6f - ( 1.0f - t ) * 0.6f + smoothstep( -0.03f, 0.03f, t - ( 1.0f - tip_dry ) ) );
	const float3 live = rt_grass_seas( g, p, 4u ).rgb, yellowing = rt_grass_seas( g, p, 5u ).rgb;
	float3 dead = thatch ? thatch_c : lerp( yellowing, rt_grass_seas( g, p, 6u ).rgb, saturate( sen * 2.0f - 1.0f ) );
	dead = rt_grass_dead_vary( lerp( dot( dead, DA_LUMINANCE ), dead, lerp( 0.82f, 1.0f, dv ) ), dv, h );
	float3 green = live * lerp( 1.0f, float3( 0.76f, 1.0f, 1.12f ), saturate( ( 0.5f - live.b / max( live.g, 1e-4f ) ) * 4.0f ) );
	const float y = dot( green, DA_LUMINANCE );
	green = max( y + ( green - y ) * 1.3f, 0.0f ) * ( dot( live, DA_LUMINANCE ) / max( y, 1e-4f ) );
	float3 c = lerp( lerp( green, yellowing, 0.25f * yb * yb ), dead, saturate( sen * 2.0f ) ) * lerp( 0.86f, 1.14f, vb );
	c *= lerp( part == 1u ? 0.85f : 0.62f, 1.04f, sqrt( t ) ) * lerp( 1.0f, lerp( 0.85f, 0.4f, sen ), 0.25f * K2.y );
	return part == 2u ? c * lerp( rt_grass_prof( g, p, 26u ).rgb, 1.0f, thatch ? 0.5f : 0.5f * smoothstep( 0.3f, 0.8f, aged ) ) : c;
}

// The albedo of a plant's hit and the share of the hemisphere's light that comes there. No shadow ray sees a crown: its
// shade on itself is the far crowns' (shrub_far_shade). Encoded as the textures are (shrub_to_albedo).
float3 rt_plant_albedo( RtGeometry g, RtInstance inst, RtTriangle t, float2 bary, RtView v, out float open )
{
	const float3 w = rt_bary3( bary );
	const float lit = t.v0.hemi * w.x + t.v1.hemi * w.y + t.v2.hemi * w.z;
	open = lit;
	// (The canopy's occlusion and its shade of itself from the sun: grass_ao, grass_canopy_sun.)
	[branch] if ( ( g.layout >> 28 ) == RT_N_REED )
	{
		open = lerp( 0.4f, 1.0f, lit * ( 2.0f - lit ) );
		const float shade = exp( -1.2f * ( 1.0f - lit ) / max( v.sun.y, 0.14f ) );
		return pow( max( rt_reed_colour( g, uint( t.v0.tc.y ), t.v0.tc.x * w.x + t.v1.tc.x * w.y + t.v2.tc.x * w.z ) * shade, 0.0f ), 1.0f / 2.2f );
	}
	[branch] if ( v.veg.x == 0xFFFFFFFFu )
		return 0.1f;
	const float4 K0 = rt_veg_season( inst, v );
	const bool leaf = ( g.layout >> 28 ) == RT_N_LEAF;
	const float3 green = rt_veg_seas( inst, v, 4u ).rgb;
	const float3 c = leaf ? rt_leaf_colour( inst, v, K0, rt_leaf_day( inst, v, K0, t.v0.tc.x, t.v0.tc.y ), lit ) : rt_veg_seas( inst, v, 9u ).rgb;
	const float4 light = rt_crown_light( inst, K0, lit, leaf ? c : green );
	open = light.x;
	return pow( max( c * light.yzw * ( leaf ? lerp( 0.5f, 1.0f, lit ) : 1.0f ), 0.0f ), 1.0f / 2.2f );
}

// The light a crown lets through where a ray meets any of its triangles, by the leaves it has today: `through` in full leaf,
// all of it with none. Keep in sync with da_veg_leaves (da_veg.cpp), by which a bare crown is left out of the scene.
float rt_canopy( uint instance_index, float through, RtView v )
{
	const RtInstance inst = rt_instance_of( instance_index, v );
	[branch] if ( v.veg.x == 0xFFFFFFFFu || !( inst.flags & RT_INST_PLANT ) || ( inst.flags & RT_INST_RED ) )
		return through;
	const float4 K0 = rt_veg_season( inst, v );
	const float marcescent = rt_veg_prof( inst, v, 18u ).x * lerp( 0.08f, 1.0f, float( inst.flags >> 28 ) * ( 1.0f / 15.0f ) );
	return lerp( 1.0f, through, saturate( max( K0.x * ( 1.0f - K0.w ), marcescent ) ) );
}

// Whether a candidate on a leaf's triangle is on the leaf: in the oval inside the triangle, as large as it is grown today.
bool rt_leaf_solid( RtGeometry g, RtInstance inst, uint primitive, float2 bary, RtView v )
{
	const float3 w = rt_bary3( bary );
	const float r2 = ( dot( w, w ) - 1.0f / 3.0f ) * 6.0f;
	[branch] if ( r2 >= 1.0f )
		return false;
	[branch] if ( v.veg.x == 0xFFFFFFFFu )
		return true;
	// (The crown's triangles go by its leaves: their records follow each other.)
	const uint orders = rt_buffers[ NonUniformResourceIndex( g.layout2 ) ].Load( ( g.albedo + primitive ) * 32u + 16u );
	const float grown = rt_leaf_day( inst, v, rt_veg_season( inst, v ), float( orders & 0xFFu ) * ( 1.0f / 255.0f ),
		float( ( orders >> 8 ) & 0xFFu ) * ( 1.0f / 255.0f ) ).grown;
	return r2 < grown * grown;
}

// ---- the alpha test --------------------------------------------------------------------------

// A candidate on a non-opaque triangle: true when the texel there is solid against the reference the
// G-buffer clips with (def_aref = da_aref_u, which the presets move). Opaque geometry that reaches the
// loop (trunks, forced non-opaque for the occlusion rule) always is. A cut-out whose mask has no
// texture here is not there at all: taken as solid it would be a whole card, a flat grey rectangle.
bool rt_alpha_solid( uint instance_id, uint instance_index, uint geometry_index, uint primitive, float2 bary, float3x4 o2w,
	float cone_w, RtView v )
{
	const RtGeometry g = rt_geometry_of( instance_id, geometry_index );
	[branch] if ( !( g.flags & RT_GEOM_ALPHA ) )
		return true;
	[branch] if ( rt_is_plant( g ) )
		return rt_leaf_solid( g, rt_instance_of( instance_index, v ), primitive, bary, v );
	const uint tex = rt_texture_index( g, v );
	[branch] if ( tex == 0xFFFFFFFFu )
		return false;
	const RtTriangle t = rt_fetch( g, primitive );
	const float3 w = rt_bary3( bary );
	const float2 tc = t.v0.tc * w.x + t.v1.tc * w.y + t.v2.tc * w.z;
	uint tw, th, levels;
	rt_textures[ NonUniformResourceIndex( tex ) ].GetDimensions( 0, tw, th, levels );
	const float lod = min( rt_cone_lod( t, o2w, cone_w, uint2( tw, th ) ), float( levels ) - 1.0f );
	return rt_textures[ NonUniformResourceIndex( tex ) ].SampleLevel( rt_linear_wrap, tc, lod ).a >= v.frame.z;
}

#endif	//	rt_geometry_hlsli_included
