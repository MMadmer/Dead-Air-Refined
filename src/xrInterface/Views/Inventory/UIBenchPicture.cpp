// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIBenchPicture.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct BenchPictureLook
{
    // The panel of the points: where the middle of the large picture was, and half of the lamp whose corner a point is.
    Fvector2 panel_middle;
    float panel_lamp;
    Fvector2 within;
    void Read(const Tuning::Section& in)
    {
        in(panel_middle, "panel_middle");
        in(panel_lamp, "panel_lamp");
        in(within, "within", 0.f, 1.f);
    }
};
const Tuning::Table<BenchPictureLook> g_bench_picture_look{"engine_bench_picture"};
} // namespace

void CUIBenchPicture::Init(CUIXml& xml, pcstr path, int index, pcstr pictures)
{
    CUIXmlInit::InitWindow(xml, path, index, this);
    m_cell = xml.ReadAttribFlt(path, index, "cell", 0.f);
    m_color = UIShape::ParseColor(xml.ReadAttrib(path, index, "color", nullptr), 0xFFFFFFFF);
    m_piece.SetOwner(this);

    const XML_NODE node = xml.NavigateToNode(xml.GetRoot(), pictures, 0);
    if (!node)
        return;
    const int count = xml.GetNodesNum(node, "thing");
    for (int i = 0; i < count; ++i)
    {
        const XML_NODE thing = xml.NavigateToNode(node, "thing", i);
        const float x = xml.ReadAttribFlt(thing, "x"), y = xml.ReadAttribFlt(thing, "y");
        m_sheets.push_back({xml.ReadAttrib(thing, "section", ""), xml.ReadAttrib(thing, "sheet", ""),
            Frect().set(x, y, x + xml.ReadAttribFlt(thing, "width"), y + xml.ReadAttribFlt(thing, "height"))});
    }
}

void CUIBenchPicture::Show(const ui::BenchView& bench)
{
    m_item = bench.item;
    m_span = bench.span;
    m_size = {};

    shared_str texture = bench.sheet;
    Frect piece = Frect().set(float(bench.at.x), float(bench.at.y), float(bench.at.x + bench.size.x),
        float(bench.at.y + bench.size.y));
    if (texture.empty())
    {
        const auto it = std::ranges::find(m_sheets, bench.item.section, &Sheet::section);
        if (it != m_sheets.end())
        {
            texture = it->texture;
            piece = it->piece;
            piece.getsize(m_span);
        }
    }
    if (!texture.empty())
    {
        m_piece.CreateShader(texture.c_str());
        m_piece.SetTextureRect(piece);
        m_piece.SetTextureColor(m_color);
        piece.getsize(m_size);
    }
    Stale();
}

float CUIBenchPicture::Proportions() const
{
    if (m_size.x > 0.f)
        return m_size.y / m_size.x;
    return float(m_item.size.y) / float(_max(m_item.size.x, 1));
}

Frect CUIBenchPicture::Place() const
{
    const Frect& room = AbsoluteRect();
    if (m_size.x <= 0.f)
        return ItemPicture::Fit(m_item, room, false, m_cell);
    const float kx = UICore::get_current_kx();
    const float scale = _min(room.width() / kx / m_size.x, room.height() / m_size.y);
    const float w = m_size.x * scale * kx, h = m_size.y * scale;
    const float left = (room.lt.x + room.rb.x - w) * .5f, top = (room.lt.y + room.rb.y - h) * .5f;
    return Frect().set(left, top, left + w, top + h);
}

Fvector2 CUIBenchPicture::At(const Fvector2& point) const
{
    const Frect place = Place();
    const Frect& room = AbsoluteRect();
    const BenchPictureLook& tuned = *g_bench_picture_look;
    const auto share = [&tuned](float at, float middle, float span)
    { return span > 0.f ? clampr((at + tuned.panel_lamp - middle) / span + .5f, tuned.within.x, tuned.within.y) : .5f; };
    return {place.lt.x - room.lt.x + place.width() * share(point.x, tuned.panel_middle.x, m_span.x),
        place.lt.y - room.lt.y + place.height() * share(point.y, tuned.panel_middle.y, m_span.y)};
}

void CUIBenchPicture::Draw()
{
    if (!m_item.section.empty())
    {
        const Frect place = Place();
        if (m_size.x > 0.f)
        {
            m_piece.SetPos(place.lt.x, place.lt.y);
            m_piece.SetSize({place.width(), place.height()});
            m_piece.Render();
        }
        else
            ItemPicture::Draw(m_item, place, false, m_color);
    }
    inherited::Draw();
}
