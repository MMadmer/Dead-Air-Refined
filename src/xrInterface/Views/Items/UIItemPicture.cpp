// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Items/UIItemPicture.h"

#include "Include/xrRender/UIRender.h"
#include "xrInterface/Views/Kit/Icons.h"
#include "xrUICore/UIQuads.h"
#include "xrUICore/ui_base.h"

int g_ui_icons_3d = 1;

namespace
{
// The picture of the model stands in place of the icon, attachments included.
bool draw_model(const UIModelPicture& model, const Frect& rect, bool upright, u32 color)
{
    if (!g_ui_icons_3d || UI().m_currentPointType == IUIRender::pttLIT)
        return false;

    // The size apart from the place: equal cells share one picture wherever the pixels of the screen cut them.
    Fvector2 at, size;
    UI().ClientToScreenScaled(at, rect.lt.x, rect.lt.y);
    UI().ClientToScreenScaled(size, rect.width(), rect.height());
    Irect pixels;
    pixels.lt.set(iFloor(at.x + 0.5f), iFloor(at.y + 0.5f));
    pixels.rb.set(pixels.lt.x + iFloor(size.x + 0.5f), pixels.lt.y + iFloor(size.y + 0.5f));

    switch (GEnv.UIRender->DrawModelPicture(model, pixels, upright, color))
    {
    case IUIRender::Picture::Drawn: return true;
    case IUIRender::Picture::Coming: UICanvas::Unready(); break;
    case IUIRender::Picture::None: break;
    }
    return false;
}

// A piece of a sheet over `part` of the place, 0 to 1 along the icon and across it.
void draw_piece(const ui::ItemIcon& icon, const Frect& place, const Frect& part, bool upright, u32 color)
{
    const ui_shader& sheet = ui::icons::Of(icon.texture);
    Fvector2 texture;
    if (!sheet->GetBaseTextureResolution(texture) || texture.x <= 0.f || texture.y <= 0.f)
        return;

    const float width = place.width(), height = place.height();
    Frect at;
    if (upright)
        at.set(place.lt.x + part.lt.y * width, place.rb.y - part.rb.x * height, place.lt.x + part.rb.y * width,
            place.rb.y - part.lt.x * height);
    else
        at.set(place.lt.x + part.lt.x * width, place.lt.y + part.lt.y * height, place.lt.x + part.rb.x * width,
            place.lt.y + part.rb.y * height);

    Fvector2 lt, rb;
    UI().ClientToScreenScaled(lt, at.lt.x, at.lt.y);
    UI().ClientToScreenScaled(rb, at.rb.x, at.rb.y);
    const float half = UI().m_currentPointType == IUIRender::pttLIT ? 0.f : 0.5f;
    for (float* edge : {&lt.x, &lt.y, &rb.x, &rb.y})
    {
        UI().AlignPixel(*edge);
        *edge -= half;
    }

    const float u0 = float(icon.at.x) * INV_GRID_WIDTH / texture.x, v0 = float(icon.at.y) * INV_GRID_HEIGHT / texture.y;
    const float u1 = float(icon.at.x + icon.size.x) * INV_GRID_WIDTH / texture.x;
    const float v1 = float(icon.at.y + icon.size.y) * INV_GRID_HEIGHT / texture.y;
    sPoly2D whole, cut;
    whole.resize(4);
    if (upright)
    {
        whole[0].set(lt.x, lt.y, u1, v0);
        whole[1].set(rb.x, lt.y, u1, v1);
        whole[2].set(rb.x, rb.y, u0, v1);
        whole[3].set(lt.x, rb.y, u0, v0);
    }
    else
    {
        whole[0].set(lt.x, lt.y, u0, v0);
        whole[1].set(rb.x, lt.y, u1, v0);
        whole[2].set(rb.x, rb.y, u1, v1);
        whole[3].set(lt.x, rb.y, u0, v1);
    }

    // What a surface keeps is cut where it is shown.
    sPoly2D* seen = &whole;
    if (!UICanvas::Recording())
    {
        const bool lit = UI().m_currentPointType == IUIRender::pttLIT;
        seen = (lit ? UI().ScreenFrustumLIT() : UI().ScreenFrustum()).ClipPoly(whole, cut);
    }
    if (!seen)
        return;

    UIQuads quads;
    quads.Poly(*seen, color);
    quads.Draw(sheet, UI().m_currentPointType);
}
} // namespace

void ItemPicture::Draw(const ui::ItemView& view, const Frect& rect, bool upright, u32 color)
{
    if (!color_get_A(color) || rect.width() <= 0.f || rect.height() <= 0.f)
        return;
    if (view.model && draw_model(*view.model, rect, upright, color))
        return;

    draw_piece(view.icon, rect, Frect().set(0.f, 0.f, 1.f, 1.f), upright, color);

    const Fvector2 whole{float(view.icon.size.x) * INV_GRID_WIDTH, float(view.icon.size.y) * INV_GRID_HEIGHT};
    if (whole.x <= 0.f || whole.y <= 0.f)
        return;
    for (const ui::ItemView::Layer& layer : view.layers)
    {
        Frect part;
        part.lt.set(layer.offset.x * layer.scale / whole.x, layer.offset.y * layer.scale / whole.y);
        part.rb.set(part.lt.x + float(layer.icon.size.x) * INV_GRID_WIDTH * layer.scale / whole.x,
            part.lt.y + float(layer.icon.size.y) * INV_GRID_HEIGHT * layer.scale / whole.y);
        draw_piece(layer.icon, rect, part, upright, color);
    }
}

Frect ItemPicture::Fit(const ui::ItemView& view, const Frect& room, bool upright, float cell)
{
    Fvector2 cells{float(std::max(view.size.x, 1)), float(std::max(view.size.y, 1))};
    if (upright)
        std::swap(cells.x, cells.y);

    // A cell is square on the screen, not in the units of a wide layout.
    const float kx = UI().get_current_kx();
    const float free = std::min(room.width() / kx / cells.x, room.height() / cells.y);
    const float side = cell > 0.f ? std::min(cell, free) : free;
    const float width = cells.x * side * kx, height = cells.y * side;
    const float x = room.lt.x + (room.width() - width) * 0.5f, y = room.lt.y + (room.height() - height) * 0.5f;
    return Frect().set(x, y, x + width, y + height);
}

void CUIItemIcon::Show(const ui::ItemView& view, bool upright, float cell)
{
    m_view = view;
    m_upright = upright;
    m_cell = cell;
}

void CUIItemIcon::DrawTexture()
{
    const ui::ItemView& shown = m_view;
    if (!m_bTextureEnable || !shown.section.size())
        return;
    Frect rect;
    GetAbsoluteRect(rect);
    ItemPicture::Draw(shown, ItemPicture::Fit(shown, rect, m_upright, m_cell), m_upright, GetTextureColor());
}
