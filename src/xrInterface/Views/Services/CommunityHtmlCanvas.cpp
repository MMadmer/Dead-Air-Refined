// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Services/CommunityHtmlCanvas.h"

#include "xrCore/DiskFiles.h"
#include "xrCore/Text/CodePage.h"
#include "xrCore/Tuning.h"
#include "xrLocalization/Languages.h"

namespace
{
struct HtmlPageData
{
    float font_size, sub_part, super_part, marker;
    u32 sheets_most;
    void Read(const Tuning::Section& in)
    {
        in(font_size, "font_size", 1.f);
        in(sub_part, "sub_part", EPS);
        in(super_part, "super_part", EPS);
        in(marker, "marker");
        in(sheets_most, "sheets_most");
    }
};
const Tuning::Table<HtmlPageData> g_html_page{"engine_html_page"};

// CSS gives each corner its own radii, a page is drawn with one pair: the largest of them, which keeps a circle a circle
float radius_x(const litehtml::border_radiuses& r)
{
    return std::max({ r.top_left_x, r.top_right_x, r.bottom_right_x, r.bottom_left_x });
}

float radius_y(const litehtml::border_radiuses& r)
{
    return std::max({ r.top_left_y, r.top_right_y, r.bottom_right_y, r.bottom_left_y });
}

// a data: URI's bytes; false for any other address
bool data_uri(std::string_view uri, xr_vector<u8>& bytes)
{
    if (uri.substr(0, 5) != "data:")
        return false;
    const size_t comma = uri.find(',');
    if (comma == std::string_view::npos || uri.substr(0, comma).find(";base64") == std::string_view::npos)
        return false;
    bytes.clear();
    u32 bits = 0;
    int count = 0;
    for (const char c : uri.substr(comma + 1))
    {
        int v;
        if (c >= 'A' && c <= 'Z')
            v = c - 'A';
        else if (c >= 'a' && c <= 'z')
            v = c - 'a' + 26;
        else if (c >= '0' && c <= '9')
            v = c - '0' + 52;
        else if (c == '+')
            v = 62;
        else if (c == '/')
            v = 63;
        else if (c == '=')
            break;
        else
            continue; // whitespace a page may wrap the data in
        bits = (bits << 6) | u32(v);
        if ((count += 6) >= 8)
        {
            count -= 8;
            bytes.push_back(u8(bits >> count));
        }
    }
    return !bytes.empty();
}
} // namespace

CommunityHtmlCanvas::~CommunityHtmlCanvas()
{
    for (auto& [_, picture] : m_pictures)
        HtmlPainter::Forget(picture.source);
}

void CommunityHtmlCanvas::SetViewport(float width, float height, float scale)
{
    m_width = width;
    m_height = height;
    m_scale = scale;
}

litehtml::position CommunityHtmlCanvas::Measure(const litehtml::document::ptr& doc)
{
    m_measuring = true;
    m_measured_any = false;
    m_measured = litehtml::position();
    doc->draw(0, 0, 0, nullptr);
    m_measuring = false;
    return m_measured_any ? m_measured : litehtml::position{};
}

bool CommunityHtmlCanvas::measure(const litehtml::position& box)
{
    if (!m_measuring)
        return false;
    if (box.width > 0 && box.height > 0)
    {
        if (!m_measured_any)
            m_measured = box;
        else
        {
            const float left = std::min(m_measured.x, box.x);
            const float top = std::min(m_measured.y, box.y);
            const float right = std::max(m_measured.right(), box.right());
            const float bottom = std::max(m_measured.bottom(), box.bottom());
            m_measured = litehtml::position(left, top, right - left, bottom - top);
        }
        m_measured_any = true;
    }
    return true;
}

bool CommunityHtmlCanvas::Rasterize(const litehtml::document::ptr& doc, const litehtml::position& area, u32 width,
    u32 height, xr_vector<u8>& rgba)
{
    if (!Valid() || !width || !height)
        return false;

    if (!m_painter.Begin(width, height, area.x, area.y, m_scale))
        return false;
    m_drawing = true;
    doc->draw(0, 0, 0, nullptr);
    while (m_clips)
        del_clip();
    m_drawing = false;
    if (!m_painter.End(rgba))
        return false;

    // premultiplied BGRA to straight RGBA, as the interface's textures blend
    for (size_t at = 0; at < rgba.size(); at += 4)
    {
        u8* const pixel = &rgba[at];
        const u32 a = pixel[3];
        const auto straight = [a](u32 value) { return a ? u8(std::min(255u, (value * 255u + a / 2) / a)) : u8(0); };
        const u8 blue = straight(pixel[0]);
        pixel[0] = straight(pixel[2]);
        pixel[1] = straight(pixel[1]);
        pixel[2] = blue;
    }
    return true;
}

litehtml::uint_ptr CommunityHtmlCanvas::create_font(const litehtml::font_description& descr, const litehtml::document*,
    litehtml::font_metrics* fm)
{
    if (!Valid())
        return 0;

    HtmlPainter::Font* const font = m_painter.MakeFont(descr, fm);
    if (!font)
        return 0;
    if (fm)
    {
        const float size = std::max(descr.size, 1.f);
        fm->font_size = size;
        fm->height = fm->ascent + fm->descent;
        fm->ch_width = m_painter.Width(*font, "0");
        fm->draw_spaces = descr.style == litehtml::font_style_italic || descr.decoration_line != litehtml::text_decoration_line_none;
        fm->sub_shift = size / g_html_page->sub_part;
        fm->super_shift = size / g_html_page->super_part;
    }
    return litehtml::uint_ptr(font);
}

void CommunityHtmlCanvas::delete_font(litehtml::uint_ptr hFont)
{
    HtmlPainter::Forget(reinterpret_cast<HtmlPainter::Font*>(hFont));
}

litehtml::pixel_t CommunityHtmlCanvas::get_default_font_size() const { return g_html_page->font_size; }

litehtml::pixel_t CommunityHtmlCanvas::text_width(const char* text, litehtml::uint_ptr hFont)
{
    const auto* const font = reinterpret_cast<const HtmlPainter::Font*>(hFont);
    return font && text && *text ? m_painter.Width(*font, text) : 0;
}

void CommunityHtmlCanvas::draw_text(litehtml::uint_ptr, const char* text, litehtml::uint_ptr hFont,
    litehtml::web_color c, const litehtml::position& pos)
{
    const auto* const font = reinterpret_cast<const HtmlPainter::Font*>(hFont);
    if (!measure(pos) && m_drawing && font && text && *text)
        m_painter.Text(*font, text, pos.x, pos.y, c);
}

void CommunityHtmlCanvas::draw_list_marker(litehtml::uint_ptr, const litehtml::list_marker& marker)
{
    if (measure(marker.pos) || !m_drawing)
        return;
    const float size = std::min(marker.pos.width, marker.pos.height) * g_html_page->marker;
    const float cx = marker.pos.x + marker.pos.width * 0.5f;
    const float cy = marker.pos.y + marker.pos.height * 0.5f;
    switch (marker.marker_type)
    {
    case litehtml::list_style_type_disc:
        m_painter.Disc(cx, cy, size, marker.color);
        break;
    case litehtml::list_style_type_circle:
        m_painter.Circle(cx, cy, size, marker.color);
        break;
    case litehtml::list_style_type_square:
        m_painter.Fill(litehtml::position(cx - size, cy - size, size * 2, size * 2), marker.color);
        break;
    default: break;
    }
}

bool CommunityHtmlCanvas::read_local(const char* src, xr_vector<u8>& bytes) const
{
    if (m_folder.empty() || !src || !src[0])
        return false;
    xr_string rel(src);
    std::ranges::replace(rel, '/', _DELIMITER);
    std::ranges::replace(rel, '\\', _DELIMITER);
    // beside the page and below it, and a scheme or a drive is neither
    if (rel[0] == _DELIMITER || rel.find("..") != xr_string::npos || rel.find(':') != xr_string::npos)
        return false;
    return ReadDiskFile((m_folder + rel).c_str(), bytes) == DiskRead::Done && !bytes.empty();
}

void CommunityHtmlCanvas::import_css(litehtml::string& text, const litehtml::string& url, litehtml::string&)
{
    // litehtml follows an import as deep as it leads, and a sheet may bring in itself under any of its names.
    const u32 most = g_html_page->sheets_most;
    xr_vector<u8> bytes;
    if (m_sheets > most || !read_local(url.c_str(), bytes))
        return;
    if (++m_sheets > most)
    {
        Msg("! [screens] %s: a page has at most %u style sheets, the rest is left out", m_folder.c_str(), most);
        return;
    }
    text.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

void CommunityHtmlCanvas::load_image(const char* src, const char*, bool)
{
    if (!Valid() || !src || m_pictures.count(src))
        return;
    Picture& picture = m_pictures[src];

    xr_vector<u8> bytes;
    if (!data_uri(src, bytes) && !read_local(src, bytes))
    {
        Msg("! [community] a picture that is not a data: URI is not shown (%.60s)", src);
        return;
    }
    picture.source = m_painter.MakePicture(bytes, picture.width, picture.height);
    if (!picture.source)
        Msg("! [community] a picture of the page does not decode");
}

void CommunityHtmlCanvas::get_image_size(const char* src, const char*, litehtml::size& sz)
{
    const auto it = src ? m_pictures.find(src) : m_pictures.end();
    sz.width = it != m_pictures.end() ? litehtml::pixel_t(it->second.width) : 0;
    sz.height = it != m_pictures.end() ? litehtml::pixel_t(it->second.height) : 0;
}

template <typename Draw>
void CommunityHtmlCanvas::in_layer(const litehtml::background_layer& layer, Draw&& draw)
{
    m_painter.Clip(layer.clip_box);
    const float rx = radius_x(layer.border_radius), ry = radius_y(layer.border_radius);
    if (rx > 0)
        m_painter.ClipRounded(layer.border_box, rx, ry);
    draw();
    if (rx > 0)
        m_painter.UnclipRounded();
    m_painter.Unclip();
}

void CommunityHtmlCanvas::draw_image(litehtml::uint_ptr, const litehtml::background_layer& layer, const std::string& url,
    const std::string&)
{
    if (measure(layer.clip_box) || !m_drawing)
        return;
    const auto it = m_pictures.find(url.c_str());
    const HtmlPainter::Picture* const picture = it != m_pictures.end() ? it->second.source : nullptr;
    if (!picture)
        return;

    in_layer(layer, [&]
    {
        const litehtml::position& origin = layer.origin_box;
        if (origin.width <= 0 || origin.height <= 0)
            return;
        const bool repeat_x = layer.repeat == litehtml::background_repeat_repeat || layer.repeat == litehtml::background_repeat_repeat_x;
        const bool repeat_y = layer.repeat == litehtml::background_repeat_repeat || layer.repeat == litehtml::background_repeat_repeat_y;
        const litehtml::position& clip = layer.clip_box;
        float x0 = origin.x, y0 = origin.y;
        if (repeat_x)
            x0 -= std::ceil((origin.x - clip.x) / origin.width) * origin.width;
        if (repeat_y)
            y0 -= std::ceil((origin.y - clip.y) / origin.height) * origin.height;
        for (float y = y0; y < (repeat_y ? clip.bottom() : y0 + 1); y += origin.height)
            for (float x = x0; x < (repeat_x ? clip.right() : x0 + 1); x += origin.width)
                m_painter.Draw(*picture, litehtml::position(x, y, origin.width, origin.height));
    });
}

void CommunityHtmlCanvas::draw_solid_fill(litehtml::uint_ptr, const litehtml::background_layer& layer,
    const litehtml::web_color& c)
{
    if (c.alpha == 0 || measure(layer.border_box) || !m_drawing)
        return;
    in_layer(layer, [&] { m_painter.Fill(layer.border_box, c); });
}

void CommunityHtmlCanvas::draw_linear_gradient(litehtml::uint_ptr, const litehtml::background_layer& layer,
    const litehtml::background_layer::linear_gradient& gradient)
{
    if (measure(layer.border_box) || !m_drawing || gradient.color_points.empty())
        return;
    in_layer(layer, [&] { m_painter.FillLinear(layer.border_box, gradient.start, gradient.end, gradient.color_points); });
}

void CommunityHtmlCanvas::draw_radial_gradient(litehtml::uint_ptr, const litehtml::background_layer& layer,
    const litehtml::background_layer::radial_gradient& gradient)
{
    if (measure(layer.border_box) || !m_drawing || gradient.color_points.empty())
        return;
    in_layer(layer, [&] { m_painter.FillRadial(layer.border_box, gradient.position, gradient.radius, gradient.color_points); });
}

// The painters have no conic gradient: its first colour stands for it
void CommunityHtmlCanvas::draw_conic_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer& layer,
    const litehtml::background_layer::conic_gradient& gradient)
{
    if (!gradient.color_points.empty())
        draw_solid_fill(hdc, layer, gradient.color_points.front().color);
}

void CommunityHtmlCanvas::draw_borders(litehtml::uint_ptr, const litehtml::borders& borders,
    const litehtml::position& draw_pos, bool)
{
    if (measure(draw_pos) || !m_drawing)
        return;
    const auto visible = [](const litehtml::border& b)
    {
        return b.width > 0 && b.style != litehtml::border_style_none && b.style != litehtml::border_style_hidden &&
            b.color.alpha > 0;
    };
    const litehtml::border* sides[] = { &borders.left, &borders.top, &borders.right, &borders.bottom };
    const auto same = [&](const litehtml::border& b)
    {
        return b.width == borders.top.width && b.color == borders.top.color && visible(b) == visible(borders.top);
    };

    // one width and colour all round: a stroke that follows the radii; else each side as a band
    if (same(borders.left) && same(borders.right) && same(borders.bottom))
    {
        if (!visible(borders.top))
            return;
        const float w = borders.top.width;
        litehtml::position inner = draw_pos;
        inner.x += w * 0.5f;
        inner.y += w * 0.5f;
        inner.width -= w;
        inner.height -= w;
        litehtml::border_radiuses r = borders.radius;
        for (float* v : { &r.top_left_x, &r.top_left_y, &r.top_right_x, &r.top_right_y, &r.bottom_right_x,
                 &r.bottom_right_y, &r.bottom_left_x, &r.bottom_left_y })
            *v = std::max(*v - w * 0.5f, 0.f);
        m_painter.Outline(inner, radius_x(r), radius_y(r), w, borders.top.color);
        return;
    }
    const litehtml::position& p = draw_pos;
    if (visible(*sides[0]))
        m_painter.Fill(litehtml::position(p.x, p.y, borders.left.width, p.height), borders.left.color);
    if (visible(*sides[1]))
        m_painter.Fill(litehtml::position(p.x, p.y, p.width, borders.top.width), borders.top.color);
    if (visible(*sides[2]))
        m_painter.Fill(litehtml::position(p.right() - borders.right.width, p.y, borders.right.width, p.height), borders.right.color);
    if (visible(*sides[3]))
        m_painter.Fill(litehtml::position(p.x, p.bottom() - borders.bottom.width, p.width, borders.bottom.width), borders.bottom.color);
}

void CommunityHtmlCanvas::transform_text(litehtml::string& text, litehtml::text_transform tt)
{
    if (text.empty() || tt == litehtml::text_transform_none)
        return;
    const litehtml::utf8_to_utf32 letters(text);
    std::u32string changed(letters);
    const size_t count = tt == litehtml::text_transform_capitalize ? 1 : changed.size();
    for (char32_t& letter : std::span(changed).first(count))
        if (letter <= type_max<char16_t>)
            letter = tt == litehtml::text_transform_lowercase ? LowerOf(char16_t(letter)) : UpperOf(char16_t(letter));
    text = litehtml::utf32_to_utf8(changed.c_str());
}

void CommunityHtmlCanvas::set_clip(const litehtml::position& pos, const litehtml::border_radiuses&)
{
    if (m_measuring || !m_drawing)
        return;
    m_painter.Clip(pos);
    ++m_clips;
}

void CommunityHtmlCanvas::del_clip()
{
    if (m_measuring || !m_drawing || !m_clips)
        return;
    m_painter.Unclip();
    --m_clips;
}

void CommunityHtmlCanvas::get_viewport(litehtml::position& viewport) const
{
    viewport = litehtml::position(0, 0, m_width, m_height);
}

void CommunityHtmlCanvas::get_media_features(litehtml::media_features& media) const
{
    media.type = litehtml::media_type_screen;
    media.width = media.device_width = m_width;
    media.height = media.device_height = m_height;
    media.color = 8;
    media.color_index = 0;
    media.monochrome = 0;
    media.resolution = 96.f;
}

void CommunityHtmlCanvas::get_language(litehtml::string& language, litehtml::string& culture) const
{
    const xr_string& code = Localization::current().code;
    const size_t region = std::min(code.find('-'), code.size());
    language.assign(code, 0, region);
    culture.assign(code, std::min(region + 1, code.size()));
}
