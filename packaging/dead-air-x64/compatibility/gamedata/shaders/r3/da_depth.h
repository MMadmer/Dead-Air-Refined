#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The view depth of the finished G-buffer's pixels. The position target stores it as a half float with the relief of
// the bump map on it, in steps of a thousandth of the distance: 3 cm at 40 m, 12 cm at 150 m. Near the camera that
// relief is the detail the occlusion and the contact shadows are made of; far away the steps are larger than it, and
// the hardware depth, finer there by an order, gives the depth.
#ifndef DA_DEPTH_H
#define DA_DEPTH_H

#include "shared\frame_constants.h"

// The depth buffer as the G-buffer left it (CRenderTarget::copy_depth). The engine binds it to every pass that reads it.
Texture2D s_depth_copy;
// 1 / view depth = (1 - depth) * x + y, for the scene's own projection.
static const float4 da_depth_project = da_frame.da_depth_project;

// Metres from which the hardware depth takes over; from twice as far it is the depth alone.
#define DA_DEPTH_NEAR	16.0f

// The view depth of a depth buffer's value.
float da_depth_to_view( float depth )
{
	return 1.0f / ( ( 1.0f - depth ) * da_depth_project.x + da_depth_project.y );
}

// The view depth of a render pixel whose position target holds z. Nothing held in the hands reaches the distance where
// the depth buffer is read, so their own projection never meets da_depth_project; the sky keeps its zero.
float da_view_z( int2 pixel, float z )
{
	[branch] if ( z > DA_DEPTH_NEAR )
	{
		const float exact = da_depth_to_view( s_depth_copy.Load( int3( pixel, 0 ) ).x );
		// The stored value bounds it: one step of the half float and the relief's height.
		const float slack = z / 1024.0f + 0.05f;
		z = lerp( z, clamp( exact, z - slack, z + slack ), saturate( z / DA_DEPTH_NEAR - 1.0f ) );
	}
	return z;
}

#endif // DA_DEPTH_H
