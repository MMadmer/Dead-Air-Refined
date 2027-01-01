// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Items/UIWpnParams.h"

#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrCore/Tuning.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// configs\engine\item_look.ltx
struct RoundsLook
{
    float tick, tick_apart;

    void Read(const Tuning::Section& in)
    {
        in(tick, "tick", EPS);
        in(tick_apart, "tick_apart");
    }
};
const Tuning::Table<RoundsLook> g_rounds_look{"engine_item_look_rounds"};
} // namespace

bool CUIWpnParams::InitFromXml(CUIXml& xml)
{
    if (!xml.NavigateToNode("wpn_params", 0))
        return false;
    ReadBlock(xml, "wpn_params");

    string256 path;
    for (const pcstr name : {"condition", "accuracy", "handling", "damage", "rpm", "reliability"})
    {
        const auto node = [&](const pcstr kind) { return strconcat(path, "wpn_params:", kind, "_", name); };
        if (!xml.NavigateToNode(node("static"), 0) && !xml.NavigateToNode(node("cap"), 0) && !xml.NavigateToNode(node("progress"), 0))
            continue;
        SRow& row = AddRow(name);
        row.sign = UIHelper::CreateStatic(xml, node("static"), row.cell, false);
        UIHelper::CreateStatic(xml, node("cap"), row.cell, false);
        ReadBar(xml, node("progress"), row);
        ReadValue(xml, strconcat(path, "wpn_params:cap_", name, "2"), row, " %");
    }

    m_ammo = UIHelper::CreateNormalWindow(xml, "wpn_params:ammo", this, false);
    if (m_ammo)
    {
        m_rounds_apart = m_ammo->GetWndPos().y;
        m_kind_size.set(xml.ReadAttribFlt("wpn_params:ammo", 0, "cell_width", 0.f), xml.ReadAttribFlt("wpn_params:ammo", 0, "cell_height", 0.f));
        m_kind_gap = xml.ReadAttribFlt("wpn_params:ammo", 0, "gap", 0.f);
        m_line_gap = xml.ReadAttribFlt("wpn_params:ammo", 0, "line_gap", m_kind_gap);
        m_magazine_least = xml.ReadAttribFlt("wpn_params:ammo", 0, "magazine_least", 0.f);
        m_tick_most = xml.ReadAttribFlt("wpn_params:ammo", 0, "tick_most", 0.f);
        m_pale = color_argb(xml.ReadAttribInt("wpn_params:ammo", 0, "pale", 255), 255, 255, 255);
        if (xml.NavigateToNode("wpn_params:ammo:loaded", 0))
        {
            m_loaded_look = UIHelper::CreateShape(xml, "wpn_params:ammo:loaded", m_ammo);
            m_loaded_look->Show(false);
        }
        if (xml.NavigateToNode("wpn_params:ammo:magazine", 0))
            m_magazine = UIHelper::CreateShape(xml, "wpn_params:ammo:magazine", m_ammo);
    }
    else
    {
        for (const pcstr node : {"wpn_params:static_ammo", "wpn_params:cap_ammo_count", "wpn_params:cap_ammo_types"})
            UIHelper::CreateStatic(xml, node, this, false);
        m_ammo_count = UIHelper::CreateStatic(xml, "wpn_params:cap_ammo_count2", this, false);
        m_ammo_used = UIHelper::CreateStatic(xml, "wpn_params:cap_ammo_used_type", this, false);
        for (size_t i = 0; i < std::size(m_ammo_types); ++i)
        {
            xr_sprintf(path, "wpn_params:static_ammo_type%zu", i + 1);
            if (!xml.NavigateToNode(path, 0))
                continue;
            m_ammo_types[i] = xr_new<CUIItemIcon>("ammo");
            m_ammo_types[i]->SetAutoDelete(true);
            AttachChild(m_ammo_types[i]);
            CUIXmlInit::InitStatic(xml, path, 0, m_ammo_types[i]);
        }
    }

    m_faults = UIHelper::CreateNormalWindow(xml, "wpn_params:faults", this, false);
    if (m_faults)
    {
        m_faults_least = m_faults->GetHeight();
        UIHelper::CreateStatic(xml, "wpn_params:faults:sign", m_faults, false);
        m_faults_words = UIHelper::CreateStatic(xml, "wpn_params:faults:words", m_faults, false);
    }
    return true;
}

void CUIWpnParams::ShowWeapon(const ui::ItemCard& card)
{
    ShowScales(card.scales);

    float bottom = RowsBottom();
    if (m_ammo)
    {
        const bool any = card.rounds && !card.rounds->kinds.empty();
        m_ammo->Show(any);
        if (any)
            bottom = PlaceRounds(*card.rounds, bottom + m_rounds_apart);
    }
    else if (card.rounds)
        ShowWords(*card.rounds);
    if (m_faults)
        bottom = PlaceFaults(card.faults, bottom);
    SetHeight(bottom);
}

CUIWpnParams::SKind& CUIWpnParams::KindAt(const size_t index)
{
    while (m_kinds.size() <= index)
    {
        SKind& kind = m_kinds.emplace_back();
        kind.icon = xr_new<CUIItemIcon>("ammo");
        kind.icon->SetAutoDelete(true);
        m_ammo->AttachChild(kind.icon);
        if (!m_loaded_look)
            continue;
        kind.loaded = xr_new<CUIShape>();
        kind.loaded->SetAutoDelete(true);
        kind.loaded->style = m_loaded_look->style;
        m_ammo->AttachChild(kind.loaded);
    }
    return m_kinds[index];
}

float CUIWpnParams::PlaceRounds(const ui::ItemRounds& rounds, const float top)
{
    const float width = GetWidth();
    const float loaded_top = m_loaded_look ? m_loaded_look->GetWndPos().y : 0.f;
    const float loaded_height = m_loaded_look ? m_loaded_look->GetHeight() : 0.f;
    const float line = std::max(m_kind_size.y, loaded_top + loaded_height) + m_line_gap;

    float x = 0.f, y = 0.f;
    for (size_t i = 0; i < rounds.kinds.size(); ++i)
    {
        const auto& [item, loaded] = rounds.kinds[i];
        SKind& kind = KindAt(i);
        const float length = m_kind_size.x * float(std::max(1, item.size.x));
        if (x > 0.f && x + length > width)
        {
            x = 0.f;
            y += line;
        }
        kind.icon->SetWndRect(Frect().set(x, y, x + length, y + m_kind_size.y));
        kind.icon->Show(item);
        kind.icon->Show(true);
        kind.icon->SetTextureColor(loaded ? 0xFFFFFFFF : m_pale);
        kind.icon->m_stat_hint_text = item.name;
        if (kind.loaded)
        {
            kind.loaded->Show(loaded);
            kind.loaded->SetWndRect(Frect().set(x, y + loaded_top, x + length, y + loaded_top + loaded_height));
        }
        x += length + m_kind_gap;
    }
    for (size_t i = rounds.kinds.size(); i < m_kinds.size(); ++i)
    {
        m_kinds[i].icon->Show(false);
        if (m_kinds[i].loaded)
            m_kinds[i].loaded->Show(false);
    }

    const bool magazine = m_magazine && rounds.most > 0;
    if (m_magazine)
        m_magazine->Show(magazine);
    float bottom = y + line;
    if (magazine)
    {
        // A tick is a round. Where the pictures leave too little room for them all, the magazine takes a line of its own.
        const float least_tick = g_rounds_look->tick;
        const float kx = UICore::get_current_kx();
        const float height = m_magazine->GetHeight();
        if (width - x < std::max(m_magazine_least, least_tick * kx * float(rounds.most)))
        {
            x = 0.f;
            y = bottom;
            bottom += height + m_line_gap;
        }
        else
            y += (m_kind_size.y - height) * 0.5f;
        float tick = std::max(least_tick, (width - x) / kx / float(rounds.most));
        float right = width;
        // two rounds are two ticks and not two slabs
        if (m_tick_most > 0.f && tick > m_tick_most)
        {
            tick = m_tick_most;
            right = x + tick * kx * float(rounds.most);
        }
        m_magazine->SetWndRect(Frect().set(x, y, right, y + height));
        SUIShapeStyle& ticks = m_magazine->style.Edit();
        ticks.segment = tick;
        ticks.gap = ticks.segment * g_rounds_look->tick_apart;
        ticks.fraction = clampr(float(rounds.left) / float(rounds.most), 0.f, 1.f);
    }
    m_ammo->SetWndRect(Frect().set(0.f, top, width, top + bottom));
    return top + bottom;
}

void CUIWpnParams::ShowWords(const ui::ItemRounds& rounds)
{
    if (m_ammo_count)
    {
        string64 text;
        xr_sprintf(text, "%d / %d", rounds.left, rounds.most);
        m_ammo_count->SetText(text);
        m_ammo_count->SetTextColor(item_tone_color(rounds.left == rounds.most ? ui::Tone::Good : rounds.left ? ui::Tone::Warn : ui::Tone::Bad, true));
    }
    if (m_ammo_used)
    {
        const auto used = std::ranges::find_if(rounds.kinds, &ui::ItemRounds::Kind::loaded);
        m_ammo_used->SetText(used != rounds.kinds.end() ? used->item.name_short.c_str() : "");
    }
    for (size_t i = 0; i < std::size(m_ammo_types); ++i)
    {
        if (!m_ammo_types[i])
            continue;
        m_ammo_types[i]->Show(i < rounds.kinds.size());
        if (i < rounds.kinds.size())
            m_ammo_types[i]->Show(rounds.kinds[i].item);
    }
}

float CUIWpnParams::PlaceFaults(const xr_string& faults, const float top)
{
    m_faults->Show(!faults.empty());
    if (faults.empty())
        return top;
    float height = m_faults_least;
    if (m_faults_words)
    {
        m_faults_words->SetWidth(GetWidth() - m_faults_words->GetWndPos().x);
        m_faults_words->SetText(faults.c_str());
        m_faults_words->AdjustHeightToText();
        height = std::max(height, m_faults_words->GetWndPos().y * 2.f + m_faults_words->GetHeight());
    }
    m_faults->SetWndRect(Frect().set(0.f, top, GetWidth(), top + height));
    return top + height;
}

bool CUIConditionParams::InitFromXml(CUIXml& xml)
{
    if (!xml.NavigateToNode("condition_params", 0))
        return false;
    ReadBlock(xml, "condition_params");
    SRow& row = AddRow("condition");
    row.sign = UIHelper::CreateStatic(xml, "condition_params:caption", row.cell, false);
    ReadBar(xml, "condition_params:progress_state", row);
    ReadValue(xml, "condition_params:cap_condition2", row, " %");
    return true;
}
