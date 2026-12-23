#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The units of the picture's light, for the raster and the ray passes alike (docs/dead-air/SPECULAR.md).
#ifndef DA_LIGHT_UNITS_H
#define DA_LIGHT_UNITS_H

// What a surface facing a light of colour 1 returns of it before its albedo: the sun, the lamps, their specular.
#define DA_LIGHT_DIFFUSE	0.7f

// The luminance of linear light and of the frame (Rec. 709). LUMINANCE_VECTOR (common_defines.h) belongs to the
// saturation of Vibrance and sat and to the exposure meter, whose look the content was made under.
#define DA_LUMINANCE	float3(0.2126f, 0.7152f, 0.0722f)

#endif // DA_LIGHT_UNITS_H
