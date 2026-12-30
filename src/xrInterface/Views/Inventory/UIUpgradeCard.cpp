// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIUpgradeCard.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

void CUIUpgradeCard::Init(CUIXml& xml, pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_xml = &xml;
    m_path = path;
    m_gap_name = xml.ReadAttribFlt(path, 0, "gap_name");
    m_gap_words = xml.ReadAttribFlt(path, 0, "gap_words");
    string256 node;
    strconcat(node, path, ":rows");
    if (xml.NavigateToNode(node, 0))
        m_rows = UIHelper::CreateShapeScrollView(xml, node, this);
}

void CUIUpgradeCard::Show(const ui::UpgradeView* upgrade)
{
    const std::optional<ui::UpgradeView> shown = upgrade ? std::optional(*upgrade) : std::nullopt;
    if (m_shown == shown)
        return;
    m_shown = shown;
    if (!m_rows)
        return;

    m_rows->Clear();
    if (upgrade)
    {
        AddWords("name", upgrade->name, m_gap_name);
        AddWords("description", upgrade->description, m_gap_words);
        for (const ui::EffectView& effect : upgrade->effects)
            AddEffect(effect);
        AddWords("refusal", upgrade->refusal, 0.f);
    }
    m_rows->ForceUpdate();
    m_rows->ScrollToBegin();
}

void CUIUpgradeCard::AddWords(pcstr name, const shared_str& words, float gap)
{
    if (words.empty())
        return;
    string256 node;
    strconcat(node, m_path.c_str(), ":", name);
    CUIStatic* const text = UIHelper::CreateStatic(*m_xml, node, nullptr, false);
    if (!text)
        return;
    text->SetTextST(words.c_str());
    text->AdjustHeightToText();
    text->SetHeight(text->GetHeight() + gap);
    m_rows->AddWindow(text, true);
}

void CUIUpgradeCard::AddEffect(const ui::EffectView& effect)
{
    string256 node;
    const auto part = [&](pcstr name) -> pcstr
    {
        strconcat(node, m_path.c_str(), ":effect:", name);
        return m_xml->NavigateToNode(node, 0) ? node : nullptr;
    };

    string256 row_node;
    strconcat(row_node, m_path.c_str(), ":effect");
    if (!m_xml->NavigateToNode(row_node, 0))
        return;
    auto* const row = xr_new<CUIWindow>("effect");
    CUIXmlInit::InitWindow(*m_xml, row_node, 0, row);

    string256 sign;
    strconcat(sign, m_path.c_str(), ":signs:", effect.property.c_str());
    if (m_xml->NavigateToNode(sign, 0))
        UIHelper::CreateNormalWindow(*m_xml, sign, row, false);
    else if (const pcstr icon = part("icon"); icon && !effect.icon.empty())
    {
        // A property of a mod has a picture of its own.
        CUIStatic* const picture = UIHelper::CreateStatic(*m_xml, icon, row, false);
        picture->InitTexture(effect.icon.c_str());
        picture->SetTextureColor(effect.color);
    }

    const pcstr sense = effect.good > 0 ? "good" : effect.good < 0 ? "bad" : "plain";
    u32 color = 0xFFFFFFFF;
    if (const pcstr at = part(sense))
        color = UIShape::ReadColor(*m_xml, at, "color", color);
    if (const pcstr arrow = effect.way ? part(effect.way > 0 ? "more" : "less") : nullptr)
        UIHelper::CreateShape(*m_xml, arrow, row)->style.Edit().fill = color;

    const pcstr comb_node = part("comb");
    const int most = comb_node ? m_xml->ReadAttribInt(comb_node, 0, "most") : 0;
    if (effect.percent > 0 && effect.percent <= most)
    {
        CUIShape* const comb = UIHelper::CreateShape(*m_xml, comb_node, row);
        SUIShapeStyle& style = comb->style.Edit();
        style.fill = color;
        // A long comb is a closer one: every tick stays a per cent.
        const float kx = UICore::get_current_kx();
        const float step = style.segment;
        const float close = _min(step, comb->GetWidth() / kx / float(effect.percent));
        style.segment *= close / step;
        style.gap *= close / step;
        comb->SetWidth(close * float(effect.percent) * kx);
    }
    else if (const pcstr value_node = part(effect.value.empty() ? "words" : "value"))
    {
        CUIStatic* const value = UIHelper::CreateStatic(*m_xml, value_node, row, false);
        value->SetTextST(effect.value.empty() ? effect.words.c_str() : effect.value.c_str());
        if (effect.good)
            value->SetTextColor(color);
    }
    m_rows->AddWindow(row, true);
}

bool CUIUpgradeCard::Read(const float by) { return m_rows && IsShown() && m_rows->ScrollAt({}, by); }

bool CUIUpgradeCard::Turn(int way)
{
    if (!m_rows || !IsShown() || m_rows->GetMaxScrollPos() <= m_rows->GetMinScrollPos())
        return false;
    return m_rows->OnMouseAction(0.f, 0.f, way < 0 ? WINDOW_MOUSE_WHEEL_UP : WINDOW_MOUSE_WHEEL_DOWN);
}
