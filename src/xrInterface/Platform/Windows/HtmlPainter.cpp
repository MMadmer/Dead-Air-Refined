// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Platform/HtmlPainter.h"

#include "xrCore/Platform/WideText.h"
#include "xrCore/Platform/Windows/Headers.h"

#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace
{
D2D1_RECT_F rect(const litehtml::position& p) { return D2D1::RectF(p.x, p.y, p.x + p.width, p.y + p.height); }

D2D1_ROUNDED_RECT rounded(const litehtml::position& box, const float rx, const float ry)
{
    return D2D1::RoundedRect(rect(box), std::min(rx, box.width * 0.5f), std::min(ry, box.height * 0.5f));
}

D2D1_COLOR_F color_of(const litehtml::web_color& c)
{
    return D2D1::ColorF(c.red / 255.f, c.green / 255.f, c.blue / 255.f, c.alpha / 255.f);
}
} // namespace

struct HtmlPainter::Font
{
    ComPtr<IDWriteTextFormat> format;
    bool underline{};
    bool strike{};
};

struct HtmlPainter::Picture
{
    ComPtr<IWICBitmap> source;
    // Of the target it was drawn into last.
    mutable ComPtr<ID2D1Bitmap> bitmap;
    mutable u32 drawing{};
};

struct HtmlPainter::State
{
    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteFontCollection> fonts;
    ComPtr<IWICImagingFactory> wic;

    ComPtr<IWICBitmap> surface;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> paint;
    u32 width{}, height{}, drawing{};

    ID2D1SolidColorBrush* brush(const litehtml::web_color& color) const
    {
        paint->SetColor(color_of(color));
        return paint.Get();
    }

    ComPtr<ID2D1GradientStopCollection> collection(const Stops stops) const
    {
        xr_vector<D2D1_GRADIENT_STOP> places;
        for (const auto& stop : stops)
            places.push_back({stop.offset, color_of(stop.color)});
        ComPtr<ID2D1GradientStopCollection> made;
        target->CreateGradientStopCollection(places.data(), UINT32(places.size()), &made);
        return made;
    }

    ComPtr<IDWriteTextLayout> layout(const Font& font, pcstr text) const
    {
        const std::wstring wide = Platform::Widen(text);
        ComPtr<IDWriteTextLayout> made;
        dwrite->CreateTextLayout(wide.c_str(), UINT32(wide.size()), font.format.Get(), 1e6f, 1e6f, &made);
        if (made && (font.underline || font.strike))
        {
            const DWRITE_TEXT_RANGE all{0, UINT32(wide.size())};
            made->SetUnderline(font.underline, all);
            made->SetStrikethrough(font.strike, all);
        }
        return made;
    }

    ComPtr<IDWriteFontFamily> family(const std::wstring& name) const
    {
        UINT32 index = 0;
        BOOL exists = FALSE;
        ComPtr<IDWriteFontFamily> found;
        if (!name.empty() && SUCCEEDED(fonts->FindFamilyName(name.c_str(), &index, &exists)) && exists)
            fonts->GetFontFamily(index, &found);
        return found;
    }
};

HtmlPainter::HtmlPainter() : m_state(std::make_unique<State>())
{
    // WIC wants COM; the process joins its multithreaded apartment whatever the thread's own is.
    [[maybe_unused]] static const bool mta = [] {
        CO_MTA_USAGE_COOKIE cookie{};
        return SUCCEEDED(CoIncrementMTAUsage(&cookie));
    }();
    State& state = *m_state;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, state.d2d.GetAddressOf())) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(state.dwrite.GetAddressOf()))) ||
        FAILED(state.dwrite->GetSystemFontCollection(&state.fonts)) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&state.wic))))
    {
        Msg("! [community] Direct2D, DirectWrite or WIC is not available");
        state.wic.Reset();
    }
}

HtmlPainter::~HtmlPainter() = default;

bool HtmlPainter::Valid() const { return m_state->wic; }

HtmlPainter::Font* HtmlPainter::MakeFont(const litehtml::font_description& description, litehtml::font_metrics* metrics)
{
    const State& state = *m_state;
    std::wstring name;
    ComPtr<IDWriteFontFamily> family;
    std::string_view families = description.family;
    while (!family && !families.empty())
    {
        const size_t comma = families.find(',');
        std::string_view next = families.substr(0, comma);
        families = comma == std::string_view::npos ? std::string_view() : families.substr(comma + 1);
        const size_t first = next.find_first_not_of(" \"'");
        if (first == std::string_view::npos)
            continue;
        name = Platform::Widen(next.substr(first, next.find_last_not_of(" \"'") - first + 1));
        family = state.family(name);
    }
    if (!family)
        family = state.family(name = L"Segoe UI");

    const auto weight = DWRITE_FONT_WEIGHT(std::clamp(description.weight, 1, 999));
    const auto style = description.style == litehtml::font_style_italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
    const float size = std::max(description.size, 1.f);
    auto font = std::make_unique<Font>();
    font->underline = (description.decoration_line & litehtml::text_decoration_line_underline) != 0;
    font->strike = (description.decoration_line & litehtml::text_decoration_line_line_through) != 0;
    if (FAILED(state.dwrite->CreateTextFormat(name.c_str(), state.fonts.Get(), weight, style, DWRITE_FONT_STRETCH_NORMAL, size,
            L"ru-ru", &font->format)))
        return nullptr;
    font->format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    ComPtr<IDWriteFont> face;
    if (metrics && family && SUCCEEDED(family->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, style, &face)))
    {
        DWRITE_FONT_METRICS units{};
        face->GetMetrics(&units);
        const float em = size / float(std::max<UINT16>(units.designUnitsPerEm, 1));
        metrics->ascent = units.ascent * em;
        metrics->descent = units.descent * em;
        metrics->x_height = units.xHeight * em;
        // DirectWrite's line carries the gap above the text; litehtml's line starts at the ascent.
        font->format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, metrics->ascent + metrics->descent, metrics->ascent);
    }
    return font.release();
}

void HtmlPainter::Forget(Font* font) { delete font; }

float HtmlPainter::Width(const Font& font, pcstr text) const
{
    DWRITE_TEXT_METRICS metrics{};
    if (const auto layout = m_state->layout(font, text))
        layout->GetMetrics(&metrics);
    return metrics.widthIncludingTrailingWhitespace;
}

HtmlPainter::Picture* HtmlPainter::MakePicture(const std::span<const u8> bytes, u32& width, u32& height)
{
    IWICImagingFactory* const wic = m_state->wic.Get();
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    auto picture = std::make_unique<Picture>();
    if (FAILED(wic->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(const_cast<u8*>(bytes.data()), DWORD(bytes.size()))) ||
        FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(wic->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.f,
            WICBitmapPaletteTypeCustom)) ||
        FAILED(wic->CreateBitmapFromSource(converter.Get(), WICBitmapCacheOnLoad, &picture->source)))
        return nullptr;
    picture->source->GetSize(&width, &height);
    return picture.release();
}

void HtmlPainter::Forget(Picture* picture) { delete picture; }

bool HtmlPainter::Begin(const u32 width, const u32 height, const float left, const float top, const float scale)
{
    State& state = *m_state;
    const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.f, 96.f);
    if (FAILED(state.wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &state.surface)) ||
        FAILED(state.d2d->CreateWicBitmapRenderTarget(state.surface.Get(), properties, &state.target)) ||
        FAILED(state.target->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0), &state.paint)))
        return false;
    state.width = width;
    state.height = height;
    ++state.drawing;
    state.target->BeginDraw();
    state.target->Clear(D2D1::ColorF(0, 0, 0, 0));
    // A transparent picture: ClearType's colour fringes would show over the menu.
    state.target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    state.target->SetTransform(D2D1::Matrix3x2F::Translation(-left, -top) * D2D1::Matrix3x2F::Scale(scale, scale));
    return true;
}

bool HtmlPainter::End(xr_vector<u8>& rgba)
{
    State& state = *m_state;
    const bool drawn = SUCCEEDED(state.target->EndDraw());
    state.paint.Reset();
    state.target.Reset();
    const ComPtr<IWICBitmap> surface = std::move(state.surface);

    ComPtr<IWICBitmapLock> lock;
    const WICRect all{0, 0, INT(state.width), INT(state.height)};
    UINT stride = 0, size = 0;
    BYTE* data = nullptr;
    if (!drawn || FAILED(surface->Lock(&all, WICBitmapLockRead, &lock)) || FAILED(lock->GetStride(&stride)) ||
        FAILED(lock->GetDataPointer(&size, &data)))
        return false;
    rgba.resize(size_t(state.width) * state.height * 4);
    for (u32 y = 0; y < state.height; ++y)
        std::memcpy(rgba.data() + size_t(y) * state.width * 4, data + size_t(y) * stride, size_t(state.width) * 4);
    return true;
}

void HtmlPainter::Clip(const litehtml::position& box)
{
    m_state->target->PushAxisAlignedClip(rect(box), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
}

void HtmlPainter::Unclip() { m_state->target->PopAxisAlignedClip(); }

void HtmlPainter::ClipRounded(const litehtml::position& box, const float rx, const float ry)
{
    ComPtr<ID2D1RoundedRectangleGeometry> shape;
    m_state->d2d->CreateRoundedRectangleGeometry(rounded(box, rx, ry), &shape);
    m_state->target->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), shape.Get()), nullptr);
}

void HtmlPainter::UnclipRounded() { m_state->target->PopLayer(); }

void HtmlPainter::Fill(const litehtml::position& box, const litehtml::web_color& color)
{
    m_state->target->FillRectangle(rect(box), m_state->brush(color));
}

void HtmlPainter::FillLinear(
    const litehtml::position& box, const litehtml::pointF& start, const litehtml::pointF& end, const Stops stops)
{
    ComPtr<ID2D1LinearGradientBrush> brush;
    const auto collection = m_state->collection(stops);
    if (collection &&
        SUCCEEDED(m_state->target->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(start.x, start.y), D2D1::Point2F(end.x, end.y)), collection.Get(), &brush)))
        m_state->target->FillRectangle(rect(box), brush.Get());
}

void HtmlPainter::FillRadial(
    const litehtml::position& box, const litehtml::pointF& center, const litehtml::pointF& radius, const Stops stops)
{
    ComPtr<ID2D1RadialGradientBrush> brush;
    const auto collection = m_state->collection(stops);
    if (collection &&
        SUCCEEDED(m_state->target->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties(D2D1::Point2F(center.x, center.y),
                                                                 D2D1::Point2F(0, 0), radius.x, radius.y),
            collection.Get(), &brush)))
        m_state->target->FillRectangle(rect(box), brush.Get());
}

void HtmlPainter::Disc(const float x, const float y, const float radius, const litehtml::web_color& color)
{
    m_state->target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius, radius), m_state->brush(color));
}

void HtmlPainter::Circle(const float x, const float y, const float radius, const litehtml::web_color& color)
{
    m_state->target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius, radius), m_state->brush(color), 1.f);
}

void HtmlPainter::Outline(
    const litehtml::position& box, const float rx, const float ry, const float width, const litehtml::web_color& color)
{
    m_state->target->DrawRoundedRectangle(rounded(box, rx, ry), m_state->brush(color), width);
}

void HtmlPainter::Draw(const Picture& picture, const litehtml::position& box)
{
    if (picture.drawing != m_state->drawing)
    {
        picture.drawing = m_state->drawing;
        picture.bitmap.Reset();
        m_state->target->CreateBitmapFromWicBitmap(picture.source.Get(), nullptr, &picture.bitmap);
    }
    if (picture.bitmap)
        m_state->target->DrawBitmap(picture.bitmap.Get(), rect(box), 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

void HtmlPainter::Text(const Font& font, pcstr text, const float x, const float y, const litehtml::web_color& color)
{
    if (const auto layout = m_state->layout(font, text))
        m_state->target->DrawTextLayout(D2D1::Point2F(x, y), layout.Get(), m_state->brush(color));
}
