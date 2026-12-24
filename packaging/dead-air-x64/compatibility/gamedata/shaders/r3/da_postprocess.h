#pragma hlsl 2021
#ifndef DA_POSTPROCESS_H
#define DA_POSTPROCESS_H

// The game's post process (CEffectorPP: injuries, blowouts, dreams): the picture doubled, faded to grey, grained and
// tinted. It works on a display's codes; an effect makes nothing brighter than white, or than the picture was.

Texture2D 	s_base0;
Texture2D 	s_base1;
Texture2D 	s_noise;
uniform float4 		c_brightness;

// The two halves of the doubled picture; `ceiling` is what the result is held to.
float3 da_pp_picture(p_postpr I, out float ceiling)
{
	const float3 a = s_base0.Sample(smp_rtlinear, I.Tex0).rgb;
	const float3 b = s_base1.Sample(smp_rtlinear, I.Tex1).rgb;
	const float3 most = max(a, b);
	ceiling = max(1.0f, max(most.r, max(most.g, most.b)));
	return (a + b) * 0.5f;
}

// I.Color: the tint and, in w, how little noise; I.Gray: the weights of the grey and, in w, how much colour stays.
float4 da_pp_effects(float3 image, float ceiling, p_postpr I)
{
	image = lerp(dot(image, I.Gray.rgb).xxx, image, I.Gray.w);
	const float3 noised = image * s_noise.Sample(smp_linear, I.Tex2).rgb * 2.0f;
	image = lerp(noised, image, I.Color.w);
	image = (image * I.Color.rgb + c_brightness.rgb) * 2.0f;
	return float4(min(image, ceiling), 1.0f);
}

#endif // DA_POSTPROCESS_H
