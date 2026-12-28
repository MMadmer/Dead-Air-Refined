#include "pch.hpp"
#include "xrInterface/Views/Pda/UIMapLegend.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/Windows/UIFrameWindow.h"
#include "xrUICore/XML/xrUIXmlParser.h"

#include <algorithm>

namespace
{
CUIWindow* legend_row(CUIXml& xml, const int index)
{
    auto* const row = xr_new<CUIWindow>("UIMapLegendItem");
    CUIXmlInit::InitWindow(xml, "item", index, row);
    xml.SetLocalRoot(xml.NavigateToNode("item", index));

    UIHelper::CreateStatic(xml, "image", row);
    for (const pcstr more : {"image_1", "image_2", "image_3"})
        UIHelper::CreateStatic(xml, more, row, false);

    CUIStatic* const words = UIHelper::CreateStatic(xml, "text_static", row);
    const float height = words->GetHeight();
    words->AdjustHeightToText();
    // One line stays in the middle of its row, several make the row higher.
    if (words->GetHeight() < height)
        words->SetHeight(height);
    row->SetHeight(std::max(words->GetWndPos().y + words->GetHeight(), row->GetHeight()));
    return row;
}
} // namespace

void UIMapLegend::init_from_xml(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);

    const XML_NODE root = xml.GetLocalRoot();
    xml.SetLocalRoot(xml.NavigateToNode(path, 0));

    UIHelper::CreateFrameWindow(xml, "background_frame", this);
    UIHelper::CreateStatic(xml, "t_caption", this);
    m_close = UIHelper::Create3tButton(xml, "btn_close", this);
    CUIScrollView* const list = UIHelper::CreateScrollView(xml, "legend_list", this);

    const int rows = xml.GetNodesNum("legend_list", 0, "item");
    const XML_NODE rows_root = xml.NavigateToNode("legend_list", 0);
    for (int i = 0; i < rows; ++i)
    {
        xml.SetLocalRoot(rows_root);
        list->AddWindow(legend_row(xml, i), true);
    }
    xml.SetLocalRoot(root);
}

void UIMapLegend::Show(const bool status)
{
    if (status == IsShown())
        return;
    inherited::Show(status);
    // The way back closes the sheet before it closes the PDA.
    if (GetParent())
        GetParent()->SetKeyboardCapture(this, status);
}

void UIMapLegend::SendMessage(CUIWindow* pWnd, const s16 msg, void* pData)
{
    if (pWnd == m_close && msg == BUTTON_CLICKED)
        Show(false);
    else
        inherited::SendMessage(pWnd, msg, pData);
}
