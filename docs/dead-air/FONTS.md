# Fonts of the interface

A font is a section of `fonts.ltx`; the interface has eleven of them (`src/xrUICore/FontManager`). What draws its letters is
one of two things:

- **a bitmap**, `texture`, `texture800` and `texture1600` of the section: a `.dds` with an `.ini` of the letters' places. A
  texel of it is a pixel of the screen, always. Fonts of the game and of mods work as they did, those of one byte a
  character (`symbol_coords`, `char widths`, `font_size`) and those of Unicode (`mb_symbol_coords`);
- **outlines**, `gamedata\fonts\<name>.ttf`: the game's own letters on a screen of more than 1440 lines, and a font of a
  module at any size.

## Screens of more than 1440 lines

The largest bitmaps of the game are drawn for 1440 lines. Up to there nothing but the bitmaps is used. Above, the text is
the one of 1440 lines drawn finer: a letter takes the room its bitmap gives it times `lines / 1440`, so lines break
where they break at 1440 and the text keeps its share of the window, and its picture comes from the outline.

`configs\dead_air_x64_fonts.ltx` says which bitmap has outlines:

```ini
[font_faces]
ui_font_graff_22_1600 = graffiti, 31.09, 23.14, 0f3a5c11   ; face, size of the em, baseline, checksum of the .dds
```

The checksum is of the picture the outlines were traced from. A mod that replaces the picture, or gives the section a
texture or a shader of its own, gets its bitmap drawn as it is.

The files are made by `python tools/ui/trace_fonts.py <folder>` from the atlases of the game's archive (`textures\ui\
ui_font_*`, unpacked, with the two corrected `.ini` files below over them); it prints for every atlas how far the outlines
are off it. The faces are ours to change by changing the tool; nothing in the engine knows their names.

`ui_font_letter_16_1600_west.ini` and `ui_font_letter_18_1600_west.ini` had each other's contents in the game's archive:
Western texts of two fonts were cut out of the wrong places on every screen of more than 1024 lines. The corrected files
ship in `textures\ui`.

## A module's own font

```ini
[ui_font_graffiti22_russian]
face = my_mod_stencil      ; gamedata\fonts\my_mod_stencil.ttf
face_size = 12             ; an em in units of the 768-line interface; without it a line is as high as the bitmap's
```

- The font is a TrueType one with TrueType outlines (`glyf`). PostScript outlines (`.otf` with CFF) and collections
  (`.ttc`) are refused with a line of the log, and the bitmap stays. Hinting, kerning, ligatures and the shaping of scripts
  that need it are not read. The contours of a letter should not overlap (a variable font's often do): the overlap would show
  as a faint line. Exporting a font with overlaps removed cures it.
- The height of a line is the font's ascent and descent (`hhea`), the width of a letter its advance; both follow the
  height of the screen. The section's `shader` is not used for the letters, its `size` and `interval` are.
- A text may be UTF-8, with every character of the font that lies in Unicode's first plane; a text that is not UTF-8
  throughout is in the code page of the language, as every text of the game is. A line breaks at spaces and between
  ideographs.
- The Mod Browser's catalog does not accept `.ttf` files yet.

## Encodings

`src/xrCore/Text/CodePage.h` is the one place that knows the code pages: Windows-1251, and 1252 or 1250 for a language
that is drawn with the `_west` or the `_cent` bitmaps. The tables are the engine's own, the system's locale has no
say in what a text reads as.

## How a letter is drawn

- `Text/TrueType.h` reads the outlines; every offset of the file is checked, since it may be anybody's.
- `Text/DistanceField.h` makes the picture of a letter: 64 texels an em, distances to the outline in a range of 8 texels.
  Red, green and blue hold distances to different edges, so that the middle one of the three keeps a corner sharp
  (V. Chlumsky's multi-channel field); alpha holds the plain distance. One picture serves every size.
- `Text/FontFaces.h` keeps the pictures. A letter is asked for when a font is made (the whole code page of the language) or
  when it is met in a text. One thread of a priority below normal draws them one after the other, those a text on the
  screen lacks first, and the thread of the interface lays what is drawn on a page before the next text. A letter that is
  not ready is not drawn: neither a frame nor a task of the scheduler waits for it.
- **A letter takes a millisecond**: 1.1 ms on average and 3.8 ms at most over the 1343 letters of the game's five faces
  (Core i7-11800H, the other cores busy). The code page of a language in the faces the interface uses is some six hundred
  letters, so it is there within a second of the loading screen; another size of a face costs nothing. The distance of a
  texel is looked for among the edges near its tile of 4x4 texels, and a tile farther from the outline than the range
  needs no search at all.
- **Pages** are the layers of one texture, `$user$ui_text`, of 512x512 texels, a megabyte each. All texts of all faces are
  drawn with one shader: the whole part of a corner's `u` is the page. The texture begins with 8 layers; the letters of one
  language in all the game's faces take five at most. When they are full it grows twice as large, up to 64 (some three
  thousand ideographs), and keeps what the layers hold. After that the page no text has drawn from for longest is filled
  anew, never one that the frame has drawn from; its letters are drawn again when a text meets them.
- `shaders\r3\xms_ui_text.ps` turns distances into coverage by the size a texel has on the screen. Below two pixels of
  range, where corners are finer than a pixel, it goes over to the plain distance.
