#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#ifndef DA_FIRE_MARCH_H
#define DA_FIRE_MARCH_H

// The march of a fire's simulated volume. It reads the field itself - temperature, burn and soot - and integrates
// emission and absorption along the ray, so a flame has an amber body, a yellow core low in it, red wisps at its edge
// and dark gaps between its tongues on its own, and the smoke over it absorbs and scatters instead of glowing.
//
// A grid's cell is some centimetres and a flame's surface is finer than that: a fine noise that runs up with the gas
// folds the surface where the field is sampled, so a tongue has an edge of its own instead of a cell's.
//
// The plumbing (ray data, near-plane case, edge re-render) is the fluid backend's; the sample and the accumulation
// are this file's.

#define OCCLUDED_PIXEL_RAYVALUE     float4(1, 0, 0, 100000)
#define Z_EPSILON	0.00001
#define Z_MAX		100000

Texture2D	sceneDepthTex;
Texture3D	colorTex;
Texture2D	rayDataTex;
Texture2D	rayDataTexSmall;
Texture2D	rayCastTex;
Texture2D	edgeTex;
Texture2D	jitterTex;
Texture3D	detailTex;	// RGB = Worley fBm at 2, 4 and 8 cells a tile (the cloud deck's detail volume)

sampler	samPointClamp;
sampler	samLinearClamp;
sampler	samRepeat;

cbuffer FluidRenderConfig
{
	float		RTWidth;
	float		RTHeight;
	float4		DiffuseLight;
	float4x4	WorldViewProjection;
	float4x4	InvWorldViewProjection;
	float		ZNear;
	float		ZFar;
	float4		gridDim;
	float4		recGridDim;
	float		maxGridDim;
	float		gridScaleFactor;
	float4		eyeOnGrid;
}

cbuffer DaFireRender
{
	float4	da_fr_a;	// x = emission gain, y = soot absorption, z = smoke albedo, w = ember gain
	float4	da_fr_b;	// xyz = the fire's own light on its smoke, w = the temperature the core reaches
	float4	da_fr_c;	// x = smoke gain, y = how much glowing soot absorbs, z = the simulation's time, w = how much is shown
	float4	da_fr_d;	// xyz = one step toward the sun in grid space, w = how hard the plume shades itself
	float4	da_fr_e;	// rgb = the sun on the plume, w = how steeply emission climbs with temperature
	float4	da_fr_f;	// x = how many cells before a face of the box everything fades out,
						// yz = the size of the target the ray was actually marched into
	float4	da_fr_g;	// x = the frame's clock, s, y = one cell, m, z = how far the fine noise folds the surface, cells,
						// w = tiles of that noise a metre
	float4	da_fr_h;	// x = the brightness a flame's core runs up to (0 = a blast: cut at a fixed level, a fireball's
						// colours), y = how fast the noise runs up the flame, m/s, z = how much of the soot glows
						// and is lit by the fire (a doused bed's steam: none), w = the reference step's share of the
						// grid's step: a cell's burning is a step's
}

struct VS_INPUT
{
	float3 pos		: POSITION;
};

struct PS_INPUT_RAYCAST
{
	float4 pos		: SV_Position;
	float3 posInGrid: POSITION;
};

//////////////////////////////////////////////////////////////////////////////////////////
//	A fireball's colour by temperature: four bands, dull red to a white-yellow core that is
//	meant to blow out.
float3 da_fr_ramp(float t)
{
	float3 c = lerp(float3(0.55, 0.05, 0.01), float3(1.00, 0.26, 0.02), smoothstep(0.06, 0.34, t));
	c = lerp(c, float3(1.70, 0.72, 0.10), smoothstep(0.32, 0.66, t));
	c = lerp(c, float3(3.10, 2.05, 0.80), smoothstep(0.62, 1.00, t));
	c = lerp(c, float3(5.60, 4.40, 2.90), smoothstep(0.96, 1.55, t));
	return c;
}

//	A wood flame's: soot glowing at 1100 to 1500 K. Photographs of campfires show a red at the tips and the edges
//	(two fifths of a flame by day), an orange body (half of it), amber toward the bed and a pale yellow only in the
//	core (a tenth). Nothing of it is white: what reads white in a photograph is the exposure, and the ceiling below
//	stands for that.
float3 da_fr_flame(float t)
{
	float3 c = lerp(float3(0.46, 0.040, 0.005), float3(0.98, 0.17, 0.012), smoothstep(0.05, 0.36, t));
	c = lerp(c, float3(1.25, 0.39, 0.026), smoothstep(0.34, 0.74, t));
	c = lerp(c, float3(1.45, 0.64, 0.065), smoothstep(0.72, 1.12, t));
	c = lerp(c, float3(1.60, 1.00, 0.240), smoothstep(1.10, 1.70, t));
	return c;
}

float3 da_fr_colour(float t)
{
	return (da_fr_h.x > 0.0) ? da_fr_flame(t) : da_fr_ramp(t);
}

//////////////////////////////////////////////////////////////////////////////////////////
//	One sample along the ray, front to back; false where the field holds nothing. The weight is a length in metres:
//	without it a long ray would simply add up more emission than a short one through the same flame.
bool DaSample(float weight, float3 O, inout float3 radiance, inout float trans)
{
	float3 texcoords = float3(O.x, 1.0 - O.y, O.z);
	float4 s = colorTex.SampleLevel(samLinearClamp, texcoords, 0);
	//	No heat, nothing burning, no soot.
	if (max(max(s.x, s.z * 4.0), s.w) < 0.003)
		return false;

	//	The fold. The noise lies in the world's metres, twice as tall as it is wide - gas that rises draws
	//	everything out along its way - and runs up with the flame, drifting sideways a little so it never repeats
	//	in place. It moves the sample across the flow: a tongue's side wrinkles, its height does not jump. Only
	//	where there is heat: the warmth round a flame reaches further than the fold does, and smoke that has
	//	cooled has no surface to wrinkle.
	[branch] if (da_fr_g.z > 0.0 && s.x > 0.02)
	{
		float3 q = O * gridDim.xyz * (da_fr_g.y * da_fr_g.w);
		q.y = (q.y - da_fr_g.x * da_fr_h.y * da_fr_g.w) * 0.5;
		q.xz += da_fr_g.x * float2(0.11, -0.07);
		const float3 n = detailTex.SampleLevel(samRepeat, q, 0).rgb - 0.6;
		const float2 fold = float2(n.r + 0.6 * n.b, n.g - 0.6 * n.b) * da_fr_g.z;
		texcoords.xz += fold * recGridDim.xz;
		s = colorTex.SampleLevel(samLinearClamp, texcoords, 0);
	}

	//	The grid has walls, and a cloud that reaches one would otherwise be sliced off square.
	//	Everything fades out over the last few cells before every face. In cells, not metres:
	//	a campfire's box is two metres across and a blast's is ten, and a fade wide enough for
	//	the second would swallow the first whole.
	const float3 eo = min(O, 1.0 - O) * gridDim.xyz;
	const float ef = saturate(min(min(eo.x, eo.y), eo.z) / max(da_fr_f.x, 1.0));
	s *= ef * ef * (3.0 - 2.0 * ef);

	const float T = s.x / max(da_fr_b.w, 0.05);
	const float burn = s.z;
	const float smoke = s.w * da_fr_c.x;

	//	Hot soot radiates, and it radiates as the fourth power of its temperature, which is
	//	what leaves the dark gaps between the tongues: a little below a dull red there is
	//	simply nothing to see. The gas that is reacting right now carries the most of it.
	const float Tn = saturate(T);
	//	What a doused bed throws up is steam and cold smoke: it is in the same field as the soot and glows with
	//	nothing, however hot the gas it rises through still is.
	const float soot = 0.20 + 8.0 * burn * da_fr_h.w + 0.60 * s.w * da_fr_h.z;
	const float3 emission = da_fr_colour(T) * pow(Tn, da_fr_e.w) * soot * da_fr_a.x;

	//	Cooled soot swallows light. Inside a flame the same soot is the thing doing the
	//	glowing, and a plume that absorbed there would hide the fire behind its own smoke -
	//	which is exactly what a flame does not do. A fireball is the opposite case: it is
	//	optically thick while it burns, and what you see is its surface, so a blast lets its
	//	hot soot absorb as well and gets a lit face and a dark limb out of it.
	const float cool = saturate(1.0 - T * 1.2);
	const float opac = lerp(cool, 1.0, da_fr_c.y);
	const float sigma = da_fr_a.y * smoke * opac;

	//	One tap toward the sun: whatever soot is between this parcel and the sun is what
	//	shades it. A single sample is enough to turn a flat grey ball into a lit one.
	float lit = 1.0;
	if (da_fr_d.w > 0.0 && smoke > 0.02)
	{
		const float ahead = colorTex.SampleLevel(samLinearClamp, texcoords + da_fr_d.xyz, 0).w;
		lit = exp(-da_fr_d.w * ahead);
	}
	//	Wood smoke is fine enough to scatter the blue end harder: under the sky it is blue-grey, not the colour
	//	of the light on it. What the fire under it lights stays the fire's colour.
	const float3 day = (da_fr_h.x > 0.0) ? float3(0.84, 0.93, 1.10) : float3(1.0, 1.0, 1.0);
	const float3 scatter = ((DiffuseLight.rgb + da_fr_e.rgb * lit) * day
		+ da_fr_b.rgb * saturate(T * 2.0 + 0.15 * s.w * da_fr_h.z)) * (da_fr_a.z * smoke * opac);

	radiance += trans * (emission + scatter) * weight;
	trans *= exp(-sigma * weight);
	return true;
}

//////////////////////////////////////////////////////////////////////////////////////////
//	per_cell: samples a cell along the ray.
float4 DaRaycastN(PS_INPUT_RAYCAST input, float per_cell)
{
	//	POINT, not linear. This texture holds a ray's entry point in grid space and its length,
	//	with sentinel values for "the scene covers this" and "the near plane cut the front face
	//	off" - none of it is a quantity you may average. Filtering it blended a real entry point
	//	with its neighbour across the volume's silhouette and handed back an entry point that is
	//	on neither ray, with a length belonging to a third: a march that starts in the middle of
	//	the fire and comes out as a bright dash.
	float4 rayData = rayDataTex.SampleLevel(samPointClamp, float2(input.pos.x / RTWidth, input.pos.y / RTHeight), 0);

	//	The scene occludes the whole ray.
	if (rayData.x < 0)
		return 0;

	//	The near plane clipped the front face away: start at the fragment itself.
	if (rayData.y < 0)
	{
		rayData.xyz = input.posInGrid;
		rayData.w = rayData.w - ZNear;
	}

	const float3 rayOrigin = rayData.xyz;
	const float Offset = jitterTex.Sample(samRepeat, input.pos.xy / 256.0).r;
	const float rayLength = rayData.w;

	//	Jittered by a screen-space pattern so the steps never band.
	const float fSamples = (rayLength / gridScaleFactor * maxGridDim) * per_cell;
	const int nSamples = floor(fSamples);
	const float3 stepVec = normalize((rayOrigin - eyeOnGrid.xyz) * gridDim.xyz) * recGridDim.xyz / per_cell;

	float3 O = rayOrigin + stepVec * Offset;
	float3 radiance = 0;
	float trans = 1.0;

	//	How far one step is in the world: the box's longest side over its cell count, over the
	//	samples a cell.
	const float stepLen = gridScaleFactor / max(maxGridDim, 1.0) / per_cell;

	int i;
	[loop]
	for (i = 0; i < nSamples; ++i)
	{
		const bool there = DaSample(stepLen, O, radiance, trans);
		O += stepVec;
		if (trans < 0.01)
			break;
		//	Empty air is walked at twice the stride: there is nothing in it to add up, the field is smooth over
		//	a cell, and most of a fire's box is empty.
		if (!there && i + 1 < nSamples)
		{
			O += stepVec;
			++i;
		}
	}
	if (i == nSamples)
		DaSample(frac(fSamples) * stepLen, O, radiance, trans);

	//	Where the ray ran into something inside the box, that something is the wood the fire
	//	stands on. The gas a step back from it is what is heating it, so the embers glow with
	//	the heat that is actually there instead of a painted-on mask. It fades at the box's faces
	//	like everything else: a ray grazing the box would otherwise light its edge.
	if (da_fr_a.w > 0.0 && trans > 0.02)
	{
		//	A cell back from where the ray ended, whatever its stride.
		const float3 E = O + stepVec * (frac(fSamples) - per_cell);
		if (all(E > 0.001) && all(E < 0.999))
		{
			const float3 eo = min(E, 1.0 - E) * gridDim.xyz;
			const float ee = saturate(min(min(eo.x, eo.y), eo.z) / max(da_fr_f.x, 1.0));
			const float efade = ee * ee * (3.0 - 2.0 * ee);
			[branch] if (efade > 0.001)
			{
				const float4 se = colorTex.SampleLevel(samLinearClamp, float3(E.x, 1.0 - E.y, E.z), 0);
				const float Te = se.x / max(da_fr_b.w, 0.05);
				//	Embers glow orange at their hottest: a wood coal never gets to a flame's yellow.
				const float3 glow = (da_fr_h.x > 0.0) ? da_fr_flame(min(Te * 0.85, 0.52)) : da_fr_ramp(Te * 0.85);
				radiance += trans * glow * saturate(Te * 1.6) * saturate(Te * 1.6) * da_fr_a.w * efade;
			}
		}
	}

	//	Premultiplied: the emission is not attenuated by the smoke's own opacity. The ceiling
	//	scales the colour whole, never a channel by itself: clamping the channels separately
	//	drags an amber flame to white and throws its hue away. A flame runs up to its ceiling the
	//	way an exposure does, never reaching it, so the thick of it keeps its tongues instead of
	//	going flat - and the ceiling is on its strongest channel, because a ceiling on the
	//	brightness lets the red of an orange flame run past what a screen shows, and the screen
	//	then shows yellow. A blast is cut at a level of brightness.
	if (da_fr_h.x > 0.0)
		radiance *= 1.0 / (1.0 + max(radiance.r, max(radiance.g, radiance.b)) / da_fr_h.x);
	else
	{
		const float lum = dot(radiance, float3(0.2126, 0.7152, 0.0722));
		if (lum > 40.0)
			radiance *= 40.0 / lum;
	}
	return float4(radiance * da_fr_c.w, (1.0 - trans) * da_fr_c.w);
}

//	The march proper: two samples a cell.
float4 DaRaycast(PS_INPUT_RAYCAST input)
{
	return DaRaycastN(input, 2.0);
}

#endif // DA_FIRE_MARCH_H
