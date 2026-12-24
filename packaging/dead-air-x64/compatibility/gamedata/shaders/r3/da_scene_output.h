#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The result of a pixel shader that writes the colour a display shows: the renderer passes every shader without the
// line above through here (SceneOutput.cpp). docs/dead-air/OUTPUT_TRANSFORM.md.
#ifndef DA_SCENE_OUTPUT_H
#define DA_SCENE_OUTPUT_H

#include "da_tone.h"

// x = the pass draws into the scene's linear targets, y = its colour is light, not a share of what the target holds.
uniform float4 da_scene_out;

float4 da_scene_output(float4 c)
{
	[branch] if (da_scene_out.x > 0.5f)
	{
		c = saturate(c);
		[branch] if (da_scene_out.y > 0.5f)
			c.rgb = da_scene_from_display(c.rgb);
	}
	return c;
}

#endif // DA_SCENE_OUTPUT_H
