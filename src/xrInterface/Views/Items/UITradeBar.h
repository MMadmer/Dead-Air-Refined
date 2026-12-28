#pragma once

#include "xrInterface/Model/Inventory.h"
#include "xrUICore/Static/UIStatic.h"

class CUIXml;

// What lies on one table of the trade: its sum and its weight.
class CUITradeBar final : public CUIStatic
{
    using inherited = CUIStatic;

    CUIStatic* m_caption{};
    CUIStatic* m_price{};
    CUIStatic* m_weight{};
    u32 m_price_color{};
    bool m_leftwards{};

public:
    CUITradeBar() : CUIStatic("Trade Bar") {}

    // The node and its trade_price, trade_weight_max and trade_caption, each optional. A sum that stands before the
    // weight goes leftwards from it with its caption; otherwise each stays where its node is.
    void init_from_xml(CUIXml& uiXml, pcstr path);

    using inherited::Show;
    // Nothing on the table: nothing is told of it. A sum the other side cannot pay is red.
    void Show(const ui::DealView& deal);

    pcstr GetDebugType() override { return "CUITradeBar"; }
};
