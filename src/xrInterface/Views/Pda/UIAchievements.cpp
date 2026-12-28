// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIAchievements.h"

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrUICore/Static/UIStatic.h"

void CUIAchievements::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_height = GetHeight();
    m_icon = UIHelper::CreateStatic(xml, pda::Node(path, "icon"), this, false);
    m_name = UIHelper::CreateStatic(xml, pda::Node(path, "name"), this, false);
    m_words = UIHelper::CreateStatic(xml, pda::Node(path, "descr"), this, false);
    m_gives = UIHelper::CreateStatic(xml, pda::Node(path, "gives"), this, false);
}

void CUIAchievements::Show(const ui::FeatView& feat)
{
    pda::show_picture(m_icon, feat.icon);
    pda::write(m_name, feat.name);
    pda::write(m_gives, feat.hint);
    m_untold = m_gives ? feat.words : feat.hint;
    if (!m_words)
        return;
    m_words->SetText(feat.words.c_str());
    m_words->AdjustHeightToText();
    constexpr float margin = 30.f;
    SetHeight(std::max(m_height, m_words->GetHeight() + margin));
}
