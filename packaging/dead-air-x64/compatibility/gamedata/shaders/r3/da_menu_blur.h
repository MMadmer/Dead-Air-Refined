#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The level under a window of the main menu (the options, a new game, the mods), blurred lightly before the tone curve
// (r4_rendertarget_phase_combine.cpp sets da_menu_blur while the menu asks for it, IGame_Persistent). A disc of taps
// on the golden angle, weighted toward its middle: one pass, no target of its own.
#ifndef DA_MENU_BLUR_H
#define DA_MENU_BLUR_H

// x: the share of the blurred picture, 0 off; y: the disc's radius in pixels of s_image
uniform float4 da_menu_blur;

float3 da_menu_blurred(Texture2D image, float2 uv)
{
    const int taps = 32;
    const float2 step = da_menu_blur.y * screen_res.zw;
    float3 sum = 0;
    float weights = 0;
    [unroll] for (int i = 0; i < taps; ++i)
    {
        const float r = sqrt((i + 0.5f) / taps);
        const float a = i * 2.39996323f;
        const float w = exp(-2.0f * r * r);
        sum += image.SampleLevel(smp_rtlinear, uv + float2(cos(a), sin(a)) * r * step, 0).rgb * w;
        weights += w;
    }
    return sum / weights;
}

#endif
