#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The boxes of the marks, instanced (da_decals.cpp): instance n is the draw's n-th record, the unit cube stretched
// along its half axes, or its middle plane alone for a mark on a pane.

#include "da_decal.h"
#include "da_raw_buffer.h"

DA_RAW( da_decals, t16 );

uniform float4 da_decal_first;	// x: the draw's first record, y: the depth of the box, 0 for its middle plane, z: the grass over it, metres

#define DA_DECAL_STRIDE	96

v2p_decal main( float4 P : POSITION, uint iid : SV_InstanceID )
{
	const uint a = ( (uint)da_decal_first.x + iid ) * DA_DECAL_STRIDE;
	v2p_decal O;
	O.c = asfloat( DA_LOAD4( da_decals, a ) );
	O.x = asfloat( DA_LOAD4( da_decals, a + 16u ) );
	O.y = asfloat( DA_LOAD4( da_decals, a + 32u ) );
	O.z = asfloat( DA_LOAD4( da_decals, a + 48u ) );
	O.part = asfloat( DA_LOAD4( da_decals, a + 64u ) );
	O.tint = asfloat( DA_LOAD4( da_decals, a + 80u ) );
	// As high as the mark is wide, but no higher than that.
	O.tint.w = min( da_decal_first.z, rcp( length( O.x.xyz ) ) ) * length( O.z.xyz );
	const float deep = P.z < 0.0f && O.tint.w > 0.0f ? O.tint.w : da_decal_first.y;
	const float3 p = O.c.xyz + O.x.xyz * ( P.x / dot( O.x.xyz, O.x.xyz ) ) + O.y.xyz * ( P.y / dot( O.y.xyz, O.y.xyz ) ) +
		O.z.xyz * ( P.z * deep / dot( O.z.xyz, O.z.xyz ) );
	O.hpos = mul( m_P, float4( p, 1.0f ) );
	return O;
}
