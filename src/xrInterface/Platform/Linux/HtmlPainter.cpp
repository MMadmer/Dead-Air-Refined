// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Platform/HtmlPainter.h"

#include "xrCore/Platform/VideoFile.h"

#include <numbers>

#include <pango/pangocairo.h>

namespace
{
template <auto Free>
struct Freed
{
    void operator()(auto* object) const { Free(object); }
};
using Description = std::unique_ptr<PangoFontDescription, Freed<pango_font_description_free>>;
using Surface = std::unique_ptr<cairo_surface_t, Freed<cairo_surface_destroy>>;
using Pattern = std::unique_ptr<cairo_pattern_t, Freed<cairo_pattern_destroy>>;
using Layout = std::unique_ptr<PangoLayout, Freed<g_object_unref>>;

float pixels(const int units) { return float(units) / PANGO_SCALE; }

Surface read_png(std::span<const u8> bytes)
{
    const auto read = [](void* from, unsigned char* to, const unsigned size) {
        auto& left = *static_cast<std::span<const u8>*>(from);
        if (size > left.size())
            return CAIRO_STATUS_READ_ERROR;
        std::memcpy(to, left.data(), size);
        left = left.subspan(size);
        return CAIRO_STATUS_SUCCESS;
    };
    return Surface(cairo_image_surface_create_from_png_stream(read, &bytes));
}

// Everything else FFmpeg reads, the first picture of it.
Surface read_picture(const std::span<const u8> bytes)
{
    Platform::VideoPicture picture;
    if (!picture.open({bytes, {}}) || picture.next() != Platform::VideoStep::Next)
        return {};
    Surface surface(cairo_image_surface_create(CAIRO_FORMAT_RGB24, int(picture.width()), int(picture.height())));
    xr_vector<u32> row(size_t(picture.width()) * picture.height());
    if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS || !picture.copy(row.data()))
        return {};
    cairo_surface_flush(surface.get());
    u8* const data = cairo_image_surface_get_data(surface.get());
    const int stride = cairo_image_surface_get_stride(surface.get());
    for (u32 y = 0; y < picture.height(); ++y)
    {
        u32* const to = reinterpret_cast<u32*>(data + size_t(y) * stride);
        const u32* const from = row.data() + size_t(y) * picture.width();
        for (u32 x = 0; x < picture.width(); ++x)
            to[x] = (from[x] & 0xff00ff00) | (from[x] & 0xff) << 16 | (from[x] >> 16 & 0xff);
    }
    cairo_surface_mark_dirty(surface.get());
    return surface;
}
} // namespace

struct HtmlPainter::Font
{
    Description description;
    float ascent{};
    bool underline{};
    bool strike{};
};

struct HtmlPainter::Picture
{
    Surface surface;
    u32 width{}, height{};
};

struct HtmlPainter::State
{
    PangoContext* text{pango_font_map_create_context(pango_cairo_font_map_get_default())};
    Surface surface;
    cairo_t* target{};

    ~State()
    {
        if (target)
            cairo_destroy(target);
        g_object_unref(text);
    }

    [[nodiscard]] Layout layout(const Font& font, pcstr words) const
    {
        Layout made(pango_layout_new(text));
        pango_layout_set_font_description(made.get(), font.description.get());
        pango_layout_set_text(made.get(), words, -1);
        if (font.underline || font.strike)
        {
            PangoAttrList* const attributes = pango_attr_list_new();
            if (font.underline)
                pango_attr_list_insert(attributes, pango_attr_underline_new(PANGO_UNDERLINE_SINGLE));
            if (font.strike)
                pango_attr_list_insert(attributes, pango_attr_strikethrough_new(TRUE));
            pango_layout_set_attributes(made.get(), attributes);
            pango_attr_list_unref(attributes);
        }
        return made;
    }

    void color(const litehtml::web_color& c) const
    {
        cairo_set_source_rgba(target, c.red / 255., c.green / 255., c.blue / 255., c.alpha / 255.);
    }

    void path(const litehtml::position& box, float rx, float ry) const
    {
        rx = std::min(rx, box.width * 0.5f);
        ry = std::min(ry, box.height * 0.5f);
        if (rx <= 0.f || ry <= 0.f)
        {
            cairo_rectangle(target, box.x, box.y, box.width, box.height);
            return;
        }
        constexpr double quarter = std::numbers::pi / 2;
        const double centres[][2] = {{box.right() - rx, box.y + ry}, {box.right() - rx, box.bottom() - ry},
            {box.x + rx, box.bottom() - ry}, {box.x + rx, box.y + ry}};
        cairo_new_sub_path(target);
        for (int corner = 0; corner < 4; ++corner)
        {
            cairo_save(target);
            cairo_translate(target, centres[corner][0], centres[corner][1]);
            cairo_scale(target, rx, ry);
            cairo_arc(target, 0, 0, 1, quarter * (corner - 1), quarter * corner);
            cairo_restore(target);
        }
        cairo_close_path(target);
    }

    void fill(const litehtml::position& box, const Pattern& pattern, const Stops stops) const
    {
        for (const auto& stop : stops)
            cairo_pattern_add_color_stop_rgba(pattern.get(), stop.offset, stop.color.red / 255., stop.color.green / 255.,
                stop.color.blue / 255., stop.color.alpha / 255.);
        cairo_set_source(target, pattern.get());
        cairo_rectangle(target, box.x, box.y, box.width, box.height);
        cairo_fill(target);
    }
};

HtmlPainter::HtmlPainter() : m_state(std::make_unique<State>()) {}
HtmlPainter::~HtmlPainter() = default;

bool HtmlPainter::Valid() const { return m_state->text; }

HtmlPainter::Font* HtmlPainter::MakeFont(const litehtml::font_description& description, litehtml::font_metrics* metrics)
{
    // (The system finds the nearest one for a family it lacks, and takes a list of them.)
    std::string families = description.family;
    std::erase_if(families, [](const char c) { return c == '"' || c == '\''; });
    const float size = std::max(description.size, 1.f);
    auto font = std::make_unique<Font>();
    font->description.reset(pango_font_description_new());
    pango_font_description_set_family(font->description.get(), families.c_str());
    pango_font_description_set_absolute_size(font->description.get(), size * PANGO_SCALE);
    pango_font_description_set_weight(font->description.get(), PangoWeight(std::clamp(description.weight, 100, 1000)));
    pango_font_description_set_style(font->description.get(),
        description.style == litehtml::font_style_italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
    font->underline = (description.decoration_line & litehtml::text_decoration_line_underline) != 0;
    font->strike = (description.decoration_line & litehtml::text_decoration_line_line_through) != 0;

    PangoFontMetrics* const units = pango_context_get_metrics(m_state->text, font->description.get(), nullptr);
    font->ascent = pixels(pango_font_metrics_get_ascent(units));
    if (metrics)
    {
        metrics->ascent = font->ascent;
        metrics->descent = pixels(pango_font_metrics_get_descent(units));
        PangoRectangle ink;
        pango_layout_get_extents(m_state->layout(*font, "x").get(), &ink, nullptr);
        metrics->x_height = pixels(ink.height);
    }
    pango_font_metrics_unref(units);
    return font.release();
}

void HtmlPainter::Forget(Font* font) { delete font; }

float HtmlPainter::Width(const Font& font, pcstr text) const
{
    PangoRectangle box;
    pango_layout_get_extents(m_state->layout(font, text).get(), nullptr, &box);
    return pixels(box.width);
}

HtmlPainter::Picture* HtmlPainter::MakePicture(const std::span<const u8> bytes, u32& width, u32& height)
{
    auto picture = std::make_unique<Picture>();
    picture->surface = read_png(bytes);
    if (cairo_surface_status(picture->surface.get()) != CAIRO_STATUS_SUCCESS)
        picture->surface = read_picture(bytes);
    if (!picture->surface)
        return nullptr;
    picture->width = width = u32(cairo_image_surface_get_width(picture->surface.get()));
    picture->height = height = u32(cairo_image_surface_get_height(picture->surface.get()));
    return width && height ? picture.release() : nullptr;
}

void HtmlPainter::Forget(Picture* picture) { delete picture; }

bool HtmlPainter::Begin(const u32 width, const u32 height, const float left, const float top, const float scale)
{
    State& state = *m_state;
    state.surface.reset(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, int(width), int(height)));
    if (cairo_surface_status(state.surface.get()) != CAIRO_STATUS_SUCCESS)
        return false;
    state.target = cairo_create(state.surface.get());
    cairo_scale(state.target, scale, scale);
    cairo_translate(state.target, -left, -top);
    pango_cairo_update_context(state.target, state.text);
    return true;
}

bool HtmlPainter::End(xr_vector<u8>& rgba)
{
    State& state = *m_state;
    const bool drawn = cairo_status(state.target) == CAIRO_STATUS_SUCCESS;
    cairo_destroy(std::exchange(state.target, nullptr));
    const Surface surface = std::move(state.surface);
    if (!drawn)
        return false;
    cairo_surface_flush(surface.get());
    const size_t row = size_t(cairo_image_surface_get_width(surface.get())) * 4;
    const int height = cairo_image_surface_get_height(surface.get());
    rgba.resize(row * height);
    for (int y = 0; y < height; ++y)
        std::memcpy(rgba.data() + y * row,
            cairo_image_surface_get_data(surface.get()) + size_t(y) * cairo_image_surface_get_stride(surface.get()), row);
    return true;
}

void HtmlPainter::Clip(const litehtml::position& box) { ClipRounded(box, 0.f, 0.f); }
void HtmlPainter::Unclip() { cairo_restore(m_state->target); }

void HtmlPainter::ClipRounded(const litehtml::position& box, const float rx, const float ry)
{
    cairo_save(m_state->target);
    m_state->path(box, rx, ry);
    cairo_clip(m_state->target);
}

void HtmlPainter::UnclipRounded() { cairo_restore(m_state->target); }

void HtmlPainter::Fill(const litehtml::position& box, const litehtml::web_color& color)
{
    m_state->color(color);
    cairo_rectangle(m_state->target, box.x, box.y, box.width, box.height);
    cairo_fill(m_state->target);
}

void HtmlPainter::FillLinear(
    const litehtml::position& box, const litehtml::pointF& start, const litehtml::pointF& end, const Stops stops)
{
    m_state->fill(box, Pattern(cairo_pattern_create_linear(start.x, start.y, end.x, end.y)), stops);
}

void HtmlPainter::FillRadial(
    const litehtml::position& box, const litehtml::pointF& center, const litehtml::pointF& radius, const Stops stops)
{
    if (radius.x <= 0.f || radius.y <= 0.f)
        return;
    // A circle of the radius 1 that the page's units are brought to.
    Pattern pattern(cairo_pattern_create_radial(0, 0, 0, 0, 0, 1));
    cairo_matrix_t matrix;
    cairo_matrix_init_scale(&matrix, 1. / radius.x, 1. / radius.y);
    cairo_matrix_translate(&matrix, -center.x, -center.y);
    cairo_pattern_set_matrix(pattern.get(), &matrix);
    m_state->fill(box, pattern, stops);
}

void HtmlPainter::Disc(const float x, const float y, const float radius, const litehtml::web_color& color)
{
    m_state->color(color);
    cairo_new_sub_path(m_state->target);
    cairo_arc(m_state->target, x, y, radius, 0, 2 * std::numbers::pi);
    cairo_fill(m_state->target);
}

void HtmlPainter::Circle(const float x, const float y, const float radius, const litehtml::web_color& color)
{
    m_state->color(color);
    cairo_set_line_width(m_state->target, 1);
    cairo_new_sub_path(m_state->target);
    cairo_arc(m_state->target, x, y, radius, 0, 2 * std::numbers::pi);
    cairo_stroke(m_state->target);
}

void HtmlPainter::Outline(
    const litehtml::position& box, const float rx, const float ry, const float width, const litehtml::web_color& color)
{
    m_state->color(color);
    cairo_set_line_width(m_state->target, width);
    m_state->path(box, rx, ry);
    cairo_stroke(m_state->target);
}

void HtmlPainter::Draw(const Picture& picture, const litehtml::position& box)
{
    cairo_t* const target = m_state->target;
    cairo_save(target);
    cairo_rectangle(target, box.x, box.y, box.width, box.height);
    cairo_clip(target);
    cairo_translate(target, box.x, box.y);
    cairo_scale(target, box.width / picture.width, box.height / picture.height);
    cairo_set_source_surface(target, picture.surface.get(), 0, 0);
    cairo_pattern_set_extend(cairo_get_source(target), CAIRO_EXTEND_PAD);
    cairo_paint(target);
    cairo_restore(target);
}

void HtmlPainter::Text(const Font& font, pcstr text, const float x, const float y, const litehtml::web_color& color)
{
    const Layout layout = m_state->layout(font, text);
    m_state->color(color);
    cairo_move_to(m_state->target, x, y + font.ascent - pixels(pango_layout_get_baseline(layout.get())));
    pango_cairo_show_layout(m_state->target, layout.get());
}
