// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UIMenuCorner.h"

#include "xrCore/ProductVersion.h"
#include "xrInterface/Model/Menu.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Menu/UICommunityPanel.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUIMenuCorner::CUIMenuCorner() : CUIWindow(CUIMenuCorner::GetDebugType())
{
    SetWndRect(Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT));

    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_menu_corner.xml");
    string128 version;
    xr_sprintf(version, "%s v%s", DeadAirRefined::ProductName, DeadAirRefined::Version);
    UIHelper::CreateStatic(xml, "version", this)->SetText(version);
    UIHelper::CreateStatic(xml, "title", this, false);
    m_notice = UIHelper::CreateStatic(xml, "notice", this);
    m_notice->SetEllipsis(true);
    m_alarm = UIHelper::CreateStatic(xml, "alarm", this);

    m_links = xr_new<CUICommunityPanel>();
    m_links->SetAutoDelete(true);
    AttachChild(m_links);

    const ui::Menu& menu = ui::menu();
    m_shown.Watch(menu.notice, [this] { ShowLine(); });
    m_shown.Watch(menu.alarm, [this] { ShowLine(); });
    StayAwake(true);
}

// One line at a time, that of the files first.
void CUIMenuCorner::ShowLine()
{
    const ui::Menu& menu = ui::menu();
    m_alarm->SetTextST(menu.alarm->c_str());
    m_alarm->SetVisible(!menu.alarm->empty());
    m_notice->SetText(menu.notice->c_str());
    m_notice->SetVisible(menu.alarm->empty() && !menu.notice->empty());
}

void CUIMenuCorner::Update()
{
    m_shown.Show(ui::menu());
    m_links->Show(g_dar_community_links != 0);
    CUIWindow::Update();
}
