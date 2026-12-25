#include "StdAfx.h"
#include "interface/ui/UINewsItemWnd.h"
#include "interface/ui/UIXmlInit.h"
#include "xrUICore/Static/UIStatic.h"
#include "alife/game_news.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "interface/ui/UIHelper.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CUINewsItemWnd::CUINewsItemWnd() : CUIWindow("CUINewsItemWnd") {}

void CUINewsItemWnd::Init(CUIXml& uiXml, LPCSTR start_from)
{
    CUIXmlInit::InitWindow(uiXml, start_from, 0, this);

    XML_NODE stored_root = uiXml.GetLocalRoot();
    XML_NODE node = uiXml.NavigateToNode(start_from, 0);
    uiXml.SetLocalRoot(node);

    m_UIImage = UIHelper::CreateStatic(uiXml, "image", this);
    m_UICaption = UIHelper::CreateStatic(uiXml, "caption_static", this, false); // no caption tag in SOC

    m_UIText = UIHelper::CreateStatic(uiXml, "text_static", this, false);
    m_UIDate = UIHelper::CreateStatic(uiXml, "date_static", this, false);

    // SOC
    if (!m_UIText)
        m_UIText = UIHelper::CreateStatic(uiXml, "text_cont", this, false);
    if (!m_UIDate)
        m_UIDate = UIHelper::CreateStatic(uiXml, "date_text_cont", this, false);

    uiXml.SetLocalRoot(stored_root);
}

void CUINewsItemWnd::Setup(const GAME_NEWS_DATA& news_data)
{
    xr_string date = InventoryUtilities::GetTimeAndDateAsString(news_data.receive_time).c_str();
    if (m_UICaption)
        date += " -";
    m_UIDate->SetText(date.c_str());
    m_UIDate->AdjustWidthToText();

    if (m_UICaption)
    {
        m_UICaption->SetTextST(news_data.news_caption.c_str());
        Fvector2 pos = m_UICaption->GetWndPos();
        pos.x = m_UIDate->GetWndPos().x + m_UIDate->GetWndSize().x + 5.0f;
        m_UICaption->SetWndPos(pos);
        m_UICaption->SetWidth(_min(m_UIText->GetWidth() - m_UIDate->GetWidth() - 5.0f, m_UICaption->GetWidth()));
    }

    m_UIText->SetTextST(news_data.news_text.c_str());
    m_UIText->AdjustHeightToText();
    float h1 = m_UIText->GetWndPos().y + m_UIText->GetHeight() + 6.0f;

    m_UIImage->InitTexture(news_data.texture_name.c_str());
    float h3 = m_UIImage->GetWndPos().y + m_UIImage->GetHeight();
    h1 = _max(h1, h3);
    SetHeight(h1);
}
