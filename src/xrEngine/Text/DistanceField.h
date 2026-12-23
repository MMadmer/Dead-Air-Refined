// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A glyph as a picture of distances to its outline, from which a shader draws it sharp at any size. Red, green and blue
// hold the distance to a part of the outline each, chosen so that the middle one of the three keeps the corners (the
// multi-channel field of V. Chlumsky); alpha holds the distance to all of it.
#pragma once

#include "TrueType.h"

struct GlyphField
{
    // The rectangle of the picture, in em from the pen: y up, zero on the line the letters stand on.
    float left{}, top{}, right{}, bottom{};
    u32 width{}, height{}; // in texels; nought for a glyph without an outline
    xr_vector<u32> texels; // R lowest; half is the outline, more is inside

    static constexpr u32 TexelsAnEm = 64;
    static constexpr u32 Range = 8;       // the texels between nought and one
    static constexpr u32 LargestSide = 510;
};

GlyphField DrawGlyphField(const GlyphOutline& outline);
