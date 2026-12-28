#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// People, mutants and things in colours of their own over a world that keeps its look or goes grey
// (r4_rendertarget_phase_marks.cpp). The colours are told apart by an eye without one kind of cones as well: they differ in
// lightness too. The numbers are those of SceneMark (xrEngine/Accessibility.h).
#ifndef DA_MARKS_H
#define DA_MARKS_H

Texture2D<float> s_marks;
// x: 0 nobody asked, 1 the marked ones in colour, 2 the rest of the world grey, as light as it was.
uniform float4 da_marks;

static const float3 da_mark_colors[5] =
{
	float3(0.0f, 0.0f, 0.0f),
	float3(1.0f, 0.30f, 0.10f),		// an enemy
	float3(0.92f, 0.92f, 0.92f),	// neutral
	float3(0.25f, 0.62f, 1.0f),		// a friend
	float3(1.0f, 0.88f, 0.15f),		// a thing
};

// The finished colour of a pixel of the G-buffer. `normal` and `position` are the view's: the shape is seen by how a face
// is turned to the eye.
float3 da_marked(float3 scene, float2 pos, float3 normal, float3 position)
{
	[branch] if (da_marks.x < 0.5f)
		return scene;
	const uint mark = uint(s_marks.Load(int3(pos, 0)) * 255.0f + 0.5f);
	[branch] if (mark > 0u && mark < 5u)
	{
		const float facing = saturate(dot(normalize(normal), -normalize(position)));
		return da_scene_from_display(da_mark_colors[mark] * (0.35f + 0.65f * facing));
	}
	[branch] if (da_marks.x > 1.5f)
		return dot(scene, float3(0.2126f, 0.7152f, 0.0722f)).xxx;
	return scene;
}

#endif // DA_MARKS_H
