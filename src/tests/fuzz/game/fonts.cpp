// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// TrueType fonts of modules.
#include "../fuzz.h"

#include "xrEngine/Text/TrueType.h"

FUZZ(font)
{
    TrueTypeFont font;
    pcstr reason{};
    if (!font.Open({bytes.begin(), bytes.end()}, reason))
        return;
    GlyphOutline outline;
    for (const char32_t character : {U' ', U'A', U'g', U'\u0416', U'\u4E00', U'\U0001F600'})
    {
        const u32 glyph = font.GlyphOf(character);
        font.Advance(glyph);
        font.Outline(glyph, outline);
    }
}
SEEDS(font) { seeds.add_file("../../packaging/dead-air-x64/compatibility/gamedata/fonts/letterica_bold.ttf"); }
