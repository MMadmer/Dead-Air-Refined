// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIWarState.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Static/UIStatic.h"

void UIWarState::InitXML(CUIXml& xml, const pcstr path, CUIWindow* const parent)
{
    parent->AttachChild(this);
    SetAutoDelete(true);
    CUIXmlInit::InitWindow(xml, path, 0, this);
    string256 node;
    strconcat(node, path, ":img");
    m_icon = UIHelper::CreateStatic(xml, node, this);
    set_hint_delay(u32(xml.ReadAttribInt(path, 0, "delay", 0)));
}

void UIWarState::ClearInfo()
{
    SetVisible(false);
    set_hint_text({});
}

bool UIWarState::UpdateInfo(const pcstr icon, const pcstr hint)
{
    if (!icon || !*icon)
        return false;
    SetVisible(true);
    m_icon->InitTexture(icon);
    set_hint_text(hint);
    return true;
}
