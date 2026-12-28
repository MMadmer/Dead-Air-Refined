// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIArtefactPanel.h"

#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/Icons.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIArtefactPanel::CUIArtefactPanel() : CUIWindow("CUIArtefactPanel") { StayAwake(true); }

void CUIArtefactPanel::InitFromXML(CUIXml& xml, pcstr path, int index)
{
    CUIXmlInit::InitWindow(xml, path, index, this);
    m_cell.x = xml.ReadAttribFlt(path, index, "cell_width", 50.f);
    m_cell.y = xml.ReadAttribFlt(path, index, "cell_height", 50.f);
    m_scale = xml.ReadAttribFlt(path, index, "scale", 0.5f);
    m_down = xml.ReadAttribInt(path, index, "vert", 0) == 1;
    m_indent = xml.ReadAttribFlt(path, index, "indent", 1.f);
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
        const Fvector2 size{float(cells.y) * INV_GRID_HEIGHT * m_scale,
            float(cells.x) * INV_GRID_WIDTH * m_scale * m_cell.x / m_cell.y};
        ItemPicture::Draw(row.value, Frect{at, {at.x + size.x, at.y + size.y}}, false, 0xFFFFFFFF);
        (m_down ? at.y : at.x) += m_indent + (m_down ? size.y : size.x);
    }
    CUIWindow::Draw();
}
