// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <memory>
#include <span>

// the file system's _import_ (Common/FSMacros.hpp) is one of litehtml's names
#pragma push_macro("_import_")
#undef _import_
#include <litehtml.h>
#pragma pop_macro("_import_")

// What a page of HTML is drawn with, into a picture in memory with its transparency kept: Direct2D and DirectWrite on
// Windows, Cairo and Pango elsewhere. Lengths are CSS pixels, texts UTF-8.
class HtmlPainter final : Noncopyable
{
public:
    struct Font;
    struct Picture;

    HtmlPainter();
    ~HtmlPainter();

    // Nothing else may be asked of one that is not: the system lacks its libraries.
    [[nodiscard]] bool Valid() const;

    // The first family of the description's list the system has. Null when there is none at all.
    [[nodiscard]] Font* MakeFont(const litehtml::font_description& description, litehtml::font_metrics* metrics);
    static void Forget(Font* font);
    [[nodiscard]] float Width(const Font& font, pcstr text) const;

    // A picture of a file: PNG, JPEG, GIF and what else the system reads. Null for any other bytes.
    [[nodiscard]] Picture* MakePicture(std::span<const u8> bytes, u32& width, u32& height);
    static void Forget(Picture* picture);

    // What is drawn between the two goes into `width` x `height` pixels: `scale` of them make a CSS pixel, and the corner of
    // the page's part at left, top is theirs. End gives them as straight RGBA, the top row first.
    [[nodiscard]] bool Begin(u32 width, u32 height, float left, float top, float scale);
    [[nodiscard]] bool End(xr_vector<u8>& rgba);

    void Clip(const litehtml::position& box);
    void Unclip();
    // The box with rounded corners, the radii along x and along y.
    void ClipRounded(const litehtml::position& box, float rx, float ry);
    void UnclipRounded();

    // A place of a gradient, 0..1, and the colour there.
    using Stops = std::span<const litehtml::background_layer::color_point>;
    void Fill(const litehtml::position& box, const litehtml::web_color& color);
    void FillLinear(const litehtml::position& box, const litehtml::pointF& start, const litehtml::pointF& end, Stops stops);
    void FillRadial(const litehtml::position& box, const litehtml::pointF& center, const litehtml::pointF& radius, Stops stops);
    void Disc(float x, float y, float radius, const litehtml::web_color& color);
    void Circle(float x, float y, float radius, const litehtml::web_color& color);
    void Outline(const litehtml::position& box, float rx, float ry, float width, const litehtml::web_color& color);
    void Draw(const Picture& picture, const litehtml::position& box);
    void Text(const Font& font, pcstr text, float x, float y, const litehtml::web_color& color);

private:
    struct State;
    std::unique_ptr<State> m_state;
};
