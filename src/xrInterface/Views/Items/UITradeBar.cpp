#include "pch.hpp"
#include "xrInterface/Views/Items/UITradeBar.h"
#include "xrInterface/Model/ItemDetails.h"
#include "xrInterface/Model/Workshop.h"
#include "xrInterface/Views/Items/UIWeightBar.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"

#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

void CUITradeBar::init_from_xml(CUIXml& uiXml, pcstr path)
{
    const XML_NODE stored_root = uiXml.GetLocalRoot();
    CUIXmlInit::InitStatic(uiXml, path, 0, this);
    uiXml.SetLocalRoot(uiXml.NavigateToNode(path, 0));

    m_caption = UIHelper::CreateStatic(uiXml, "trade_caption", this, false);
    m_price = UIHelper::CreateStatic(uiXml, "trade_price", this, false);
    m_weight = UIHelper::CreateStatic(uiXml, "trade_weight_max", this, false);
    if (m_price)
        m_price_color = m_price->TextItemControl()->GetTextColor();

    m_leftwards = m_price && m_weight && m_price->GetWndPos().x < m_weight->GetWndPos().x;

    uiXml.SetLocalRoot(stored_root);
}

void CUITradeBar::Show(const ui::DealView& deal)
{
    const bool laid = deal.sum || deal.weight > 0.f;
    for (CUIStatic* part : {m_caption, m_price, m_weight})
        if (part)
            part->SetVisible(laid);
    if (!laid)
        return;

    if (m_price)
    {
        m_price->SetText(ui::sum_words(deal.sum).c_str());
        if (m_leftwards)
            m_price->AdjustWidthToText();

        u32 color = m_price_color;
        if (!deal.affordable)
            UITheme::Color("negative", color);
        m_price->TextItemControl()->SetTextColor(color);
    }
    if (m_weight)
        m_weight->SetText((ui::decimal(deal.weight, g_carried_weight->digits) + " " + StringTable().translate("st_kg").c_str()).c_str());

    if (!m_leftwards)
        return;
    const float gap = g_carried_weight->gap;
    const float price_at = m_weight->GetWndPos().x - m_price->GetWidth() - gap;
    m_price->SetWndPos({price_at, m_price->GetWndPos().y});
    if (m_caption)
        m_caption->SetWndPos({price_at - m_caption->GetWidth() - gap, m_caption->GetWndPos().y});
}
