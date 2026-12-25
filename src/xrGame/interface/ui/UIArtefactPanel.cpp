#include "StdAfx.h"
#include "interface/ui/UIArtefactPanel.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "interface/ui/UIXmlInit.h"

#include "item/Artefact.h"
#include "object/GameObject.h"
#include "base/item_def.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIArtefactPanel::CUIArtefactPanel() : CUIWindow(CUIArtefactPanel::GetDebugType())
{
    m_cell_size.set(50.0f, 50.0f);
    m_fScale = 0.5f;
}

void CUIArtefactPanel::InitFromXML(CUIXml& xml, pcstr path, int index)
{
    CUIXmlInit::InitWindow(xml, path, index, this);

    m_cell_size.x = xml.ReadAttribFlt(path, index, "cell_width", 50.0f);
    m_cell_size.y = xml.ReadAttribFlt(path, index, "cell_height", 50.0f);
    m_fScale      = xml.ReadAttribFlt(path, index, "scale", 0.5f);
    m_bVert       = xml.ReadAttribInt(path, index, "vert") == 1;
    m_iIndent     = xml.ReadAttribInt(path, index, "indent", 1);
}

void CUIArtefactPanel::InitIcons(const xr_vector<const CArtefact*>& artefacts)
{
    m_vRects.clear();
    m_vShaders.clear();

    for (const CArtefact* artefact : artefacts)
    {
        const shared_str& sectionName = artefact->cNameSect();
        m_vShaders.push_back(InventoryUtilities::GetItemIconsShader(sectionName));
        m_vRects.push_back(item_icon(sectionName).texture_rect());
    }
}

void CUIArtefactPanel::Draw()
{
    float x = 0.0f;
    float y = 0.0f;

    Frect rect;
    GetAbsoluteRect(rect);
    x = rect.lt.x;
    y = rect.lt.y;

    float _s = m_cell_size.x/m_cell_size.y;

    for (size_t i = 0; i < m_vRects.size(); ++i)
    {
        const Frect& r = m_vRects[i];
        Fvector2 size;
        size.x = m_fScale*(r.rb.y - r.lt.y);
        size.y = _s*m_fScale*(r.rb.x - r.lt.x);

        m_StaticItem.SetShader(m_vShaders[i]);
        m_StaticItem.SetTextureRect(r);
        m_StaticItem.SetSize(size);
        m_StaticItem.SetPos(x, y);
        if (!m_bVert)
            x = x + m_iIndent + size.x;
        else
            y = y + m_iIndent + size.y;

        m_StaticItem.Render();
    }

    CUIWindow::Draw();
}
