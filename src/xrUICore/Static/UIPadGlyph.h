// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The buttons of the gamepad in use as they are printed on it - Xbox, PlayStation or Nintendo -, and the mouse with its
// button lit, drawn per pixel by xms_ui_shape. Its colours are the theme's: pad_fill, pad_line, pad_sign, pad_green, pad_red, pad_blue, pad_yellow,
// pad_pink.
class CUIWindow;

namespace UIPadGlyph
{
// In a square of `size` round `centre`, absolute, in layout units. False when `key` is neither of a gamepad nor of a mouse.
bool Draw(int key, const Fvector2& centre, float size, float alpha = 1.f);

// Of the sign, in layout units: a key of the keyboard is a chip with its name.
float Width(int key, float size);
// "glyph text": the sign, a gap and the words, from `left` on. Answers the width taken. A key of the keyboard is drawn too.
float DrawHint(int key, pcstr text, const Fvector2& left, float size, float alpha = 1.f);
float HintWidth(int key, pcstr text, float size);

// In place of a caption that names a key: from the left edge of `label`.
bool DrawInPlaceOf(CUIWindow& label, int key);

// The gamepad is what the player holds.
bool InUse();
} // namespace UIPadGlyph
