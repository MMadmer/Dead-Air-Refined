// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UISaveRow.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Menu/UISaveShot.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

void CUISaveRow::InitFromXml(CUIXml& xml, pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    string256 node;
    if (xml.NavigateToNode(strconcat(node, path, ":shot"), 0))
    {
        m_shot = xr_new<CUISaveShot>();
        m_shot->SetAutoDelete(true);
        AttachChild(m_shot);
        m_shot->InitFromXml(xml, node);
    }
    m_title = UIHelper::CreateStatic(xml, strconcat(node, path, ":name"), this, false);
    if (m_title)
        m_title->SetEllipsis(true);
    m_level = UIHelper::CreateStatic(xml, strconcat(node, path, ":level"), this, false);
    m_date = UIHelper::CreateStatic(xml, strconcat(node, path, ":date"), this, false);
    m_mark = UIHelper::CreateStatic(xml, strconcat(node, path, ":mark"), this, false);
    SetMarked(false);
}

void CUISaveRow::SetSave(pcstr name)
{
    m_name = name;
    m_line = ui::menu().save(Save());
    if (m_shot)
        m_shot->SetSave(name);
    ShowLine();
}

bool CUISaveRow::Damaged() const
{
    // Out of sight the row does not look whether it has been read by now.
    const ui::SaveLine::State state = m_line.state == ui::SaveLine::State::Reading ? ui::menu().save(Save()).state : m_line.state;
    return state == ui::SaveLine::State::Damaged;
}

void CUISaveRow::SetMarked(bool marked)
{
    if (m_mark)
        m_mark->SetVisible(marked);
}

void CUISaveRow::ShowLine()
{
    if (m_title)
        m_title->SetText(m_line.title.empty() ? Save() : m_line.title.c_str());
    if (m_level)
        m_level->SetTextST(xr_text(m_line.level));
    if (m_date)
        m_date->SetText(xr_text(m_line.written));
    StayAwake(m_line.state == ui::SaveLine::State::Reading);
}

void CUISaveRow::Update()
{
    CUIWindow::Update();
    if (m_line.state != ui::SaveLine::State::Reading || m_name.empty())
        return;
    if (Change(m_line, ui::menu().save(Save())))
        ShowLine();
}
