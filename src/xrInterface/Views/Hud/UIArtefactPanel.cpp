// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIArtefactPanel.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/Icons.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct BeltLook
{
    float cell_width, cell_height, scale, indent;
    void Read(const Tuning::Section& in)
    {
        in(cell_width, "cell_width");
        in(cell_height, "cell_height", 1.f);
        in(scale, "scale");
        in(indent, "indent");
    }
};
const Tuning::Table<BeltLook> g_belt_look{"engine_hud_look_artefacts"};
} // namespace

CUIArtefactPanel::CUIArtefactPanel() : CUIWindow("CUIArtefactPanel") { StayAwake(true); }

void CUIArtefactPanel::InitFromXML(CUIXml& xml, pcstr path, int index)
{
    CUIXmlInit::InitWindow(xml, path, index, this);
    m_cell.x = xml.ReadAttribFlt(path, index, "cell_width", g_belt_look->cell_width);
    m_cell.y = xml.ReadAttribFlt(path, index, "cell_height", g_belt_look->cell_height);
    m_scale = xml.ReadAttribFlt(path, index, "scale", g_belt_look->scale);
    m_down = xml.ReadAttribInt(path, index, "vert", 0) == 1;
    m_indent = xml.ReadAttribFlt(path, index, "indent", g_belt_look->indent);
    m_by_option = xml.ReadAttribInt(path, index, "by_option", 0) == 1;
    m_binder.Watch(ui::hud().belt, [this] { Stale(); });
}

void CUIArtefactPanel::Update()
{
    m_binder.Show(ui::hud());
    CUIWindow::Update();
}

void CUIArtefactPanel::Draw()
{
    Frect place;
    GetAbsoluteRect(place);
    Fvector2 at = place.lt;
    for (const auto& row : ui::hud().belt.Rows())
    {
        const Ivector2& cells = row.value.icon.size;
        const Fvector2 size{float(cells.y) * ui::icons::g_sheets->cell.y * m_scale,
            float(cells.x) * ui::icons::g_sheets->cell.x * m_scale * m_cell.x / m_cell.y};
        ItemPicture::Draw(row.value, Frect{at, {at.x + size.x, at.y + size.y}}, false, 0xFFFFFFFF);
        (m_down ? at.y : at.x) += m_indent + (m_down ? size.y : size.x);
    }
    CUIWindow::Draw();
}
