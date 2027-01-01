// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Items/UIItemFacts.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrCore/Tuning.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// configs\engine\item_look.ltx
struct FactsLook
{
    float closest, effects_bottom;

    void Read(const Tuning::Section& in)
    {
        in(closest, "closest", 0.f, 1.f);
        in(effects_bottom, "effects_bottom");
    }
};
const Tuning::Table<FactsLook> g_facts_look{"engine_item_look_facts"};
} // namespace

void CUIItemFacts::ReadBlock(CUIXml& xml, const pcstr node, const pcstr line, const float bottom)
{
    CUIXmlInit::InitWindow(xml, node, 0, this);
    m_flow = xml.ReadAttribInt(node, 0, "flow", 0) == 1;
    m_step = xml.ReadAttribFlt(node, 0, "row_step", 0.f);
    m_gap = xml.ReadAttribFlt(node, 0, "gap", 0.f);
    m_bottom = xml.ReadAttribFlt(node, 0, "bottom", bottom);
    m_rule.Init(xml, node, line, *this);
}

bool CUIItemFacts::InitFacts(CUIXml& xml, const pcstr node)
{
    const CONST_XML_NODE root = xml.NavigateToNode(node, 0);
    if (!root)
        return false;
    ReadBlock(xml, node, "prop_line", 0.f);

    for (CONST_XML_NODE child = root->FirstElement(); child; child = child->NextElement())
    {
        string256 path, part;
        strconcat(path, node, ":", child->Value());
        if (!xml.NavigateToNode(strconcat(part, path, ":value"), 0) && !xml.NavigateToNode(strconcat(part, path, ":caption"), 0))
            continue;

        SRow& row = m_rows.emplace_back();
        row.name = child->Value();
        row.cell = UIHelper::CreateNormalWindow(xml, path, this);
        row.sign = UIHelper::CreateStatic(xml, strconcat(part, path, ":caption"), row.cell, false);
        row.worded = xml.NavigateToNode(strconcat(part, path, ":caption:text"), 0);
        row.picture = xml.Read(strconcat(part, path, ":caption:texture"), 0, "");
        row.picture_bad = xml.Read(strconcat(part, path, ":texture_minus"), 0, "");

        strconcat(part, path, ":value");
        row.value = UIHelper::CreateStatic(xml, part, row.cell, false);
        row.words = UIHelper::CreateStatic(xml, strconcat(part, path, ":name"), row.cell, false);
        row.time = UIHelper::CreateStatic(xml, strconcat(part, path, ":time"), row.cell, false);
        strconcat(part, path, ":value");
        if (!row.value)
            continue;
        row.magnitude = xml.ReadAttribFlt(part, 0, "magnitude", 1.f);
        row.decimals = xml.ReadAttribInt(part, 0, "decimals", 0);
        row.with_sign = xml.ReadAttribInt(part, 0, "show_sign", 1) == 1;
        if (const pcstr unit = xml.ReadAttrib(part, 0, "unit_str", ""); unit[0])
            row.unit = StringTable().translate(unit);
        if (xml.NavigateToNode(strconcat(part, path, ":value:positive_color"), 0))
            row.good = CUIXmlInit::GetColor(xml, part, 0, 0xFFFFFFFF);
        if (xml.NavigateToNode(strconcat(part, path, ":value:negative_color"), 0))
            row.bad = CUIXmlInit::GetColor(xml, part, 0, 0xFFFFFFFF);
    }
    return true;
}

bool CUIItemFacts::InitEffects(CUIXml& xml, const pcstr node)
{
    if (!xml.NavigateToNode(node, 0))
        return false;
    ReadBlock(xml, node, "upgr_line", g_facts_look->effects_bottom);
    m_effect_height = GetHeight();

    string256 path;
    m_effect_sign = UIHelper::CreateStatic(xml, strconcat(path, node, ":icon"), this, false);
    m_effect_words = UIHelper::CreateStatic(xml, strconcat(path, node, ":text"), this, false);
    for (CUIStatic* const look : {m_effect_sign, m_effect_words})
    {
        if (look)
            look->Show(false);
    }

    const CONST_XML_NODE signs = xml.NavigateToNode(strconcat(path, node, ":signs"), 0);
    for (CONST_XML_NODE child = signs ? signs->FirstElement() : nullptr; child; child = child->NextElement())
    {
        string256 sign;
        strconcat(sign, path, ":", child->Value());
        auto& [property, style] = m_signs.emplace_back();
        property = child->Value();
        UIShape::Read(xml, sign, 0, style);
    }
    return true;
}

void CUIItemFacts::Begin()
{
    for (const SRow& row : m_rows)
        row.cell->Show(false);
    m_shown.clear();
}

void CUIItemFacts::Place(const SRow& row, const bool number)
{
    row.cell->Show(true);
    if (row.value)
        row.value->Show(number);

    float length = row.cell->GetWidth();
    if (m_flow)
    {
        length = row.sign ? row.sign->GetWndPos().x + row.sign->GetWidth() : 0.f;
        if (row.value && number)
        {
            row.value->AdjustWidthToText();
            length = row.value->GetWndPos().x + row.value->GetWidth();
        }
        if (row.time)
            length = std::max(length, row.time->GetWndPos().x + row.time->GetWidth());
    }
    m_shown.push_back({row.cell, length});
}

bool CUIItemFacts::End()
{
    float y = m_rule.Below();
    if (m_flow && !m_shown.empty())
    {
        const float width = GetWidth();
        float all = 0.f;
        for (const SShown& it : m_shown)
            all += it.length;
        // they spread as far apart as the line lets them
        const float gap = clampr((width - all) / float(std::max<size_t>(m_shown.size(), 2) - 1), m_gap * g_facts_look->closest, m_gap);

        float x = 0.f;
        for (const auto& [cell, length] : m_shown)
        {
            if (x > 0.f && x + length > width + 1.f)
            {
                x = 0.f;
                y += m_step;
            }
            cell->SetWndRect(Frect().set(x, y, x + length, y + cell->GetHeight()));
            x += length + gap;
        }
        y += m_step;
        m_rule.Stretch(width);
    }
    else
    {
        for (const auto& [cell, length] : m_shown)
        {
            cell->SetWndPos({cell->GetWndPos().x, y});
            y += cell->GetHeight();
        }
    }
    SetHeight(y + m_bottom);
    return !m_shown.empty();
}

bool CUIItemFacts::ShowFacts(const std::span<const ui::ItemFact> facts)
{
    Begin();
    for (const ui::ItemFact& fact : facts)
    {
        const auto row = std::ranges::find(m_rows, fact.row, &SRow::name);
        if (row == m_rows.end())
            continue;

        const bool bad = fact.tone == ui::Tone::Bad;
        const u32 negative = row->bad ? *row->bad : item_tone_color(ui::Tone::Bad, true);
        if (row->sign)
        {
            row->sign->m_stat_hint_text = fact.name;
            if (row->worded)
                row->sign->SetText(fact.name.c_str());
            if (row->picture_bad.size() && row->picture.size())
                row->sign->InitTexture((bad ? row->picture_bad : row->picture).c_str());
        }
        if (row->words)
            row->words->SetText(fact.name.c_str());
        if (row->time)
            UIHelper::TellTimeLeft(*row->time, fact.left, fact.whole);
        const bool number = !fis_zero(fact.value);
        if (row->value && number)
        {
            xr_string text = ui::decimal(fact.value * row->magnitude, row->decimals, row->with_sign);
            if (row->unit.size())
                text.append(" ").append(row->unit.c_str());
            row->value->SetText(text.c_str());
            row->value->SetTextColor(bad ? negative : fact.tone == ui::Tone::Good && row->good ? *row->good : item_tone_color(fact.tone, true));
        }
        Place(*row, number);
    }
    return End();
}

float CUIItemFacts::FitWidth()
{
    float width = 0.f;
    for (const SRow& row : m_rows)
    {
        if (!row.cell->IsShown())
            continue;
        if (row.value)
            row.value->AdjustWidthToText();
        for (const CUIStatic* const part : {row.sign, row.value, row.words, row.time})
            if (part && part->IsShown())
                width = std::max(width, part->GetWndPos().x + part->GetWidth());
    }
    for (const SRow& row : m_rows)
        row.cell->SetWidth(width);
    SetWidth(width);
    return width;
}

CUIItemFacts::SRow& CUIItemFacts::EffectAt(const size_t index)
{
    while (m_rows.size() <= index)
    {
        SRow& row = m_rows.emplace_back();
        row.cell = xr_new<CUIWindow>("property");
        row.cell->SetAutoDelete(true);
        row.cell->SetWndSize({GetWidth(), m_effect_height});
        AttachChild(row.cell);
        if (m_effect_sign)
        {
            row.sign = xr_new<CUIStatic>("icon");
            row.sign->SetAutoDelete(true);
            row.sign->SetWndRect(m_effect_sign->GetWndRect());
            row.sign->SetStretchTexture(true);
            row.cell->AttachChild(row.sign);

            row.drawn = xr_new<CUIShape>();
            row.drawn->SetAutoDelete(true);
            row.drawn->SetWndRect(row.sign->GetWndRect());
            row.cell->AttachChild(row.drawn);
        }
        if (m_effect_words)
            row.value = item_text_like(*m_effect_words, *row.cell);
    }
    return m_rows[index];
}

bool CUIItemFacts::ShowEffects(const std::span<const ui::EffectView> effects)
{
    Begin();
    for (size_t i = 0; i < effects.size(); ++i)
    {
        const ui::EffectView& effect = effects[i];
        const SRow& row = EffectAt(i);
        const auto drawn = std::ranges::find(m_signs, effect.property, &std::pair<shared_str, SUIShapeStyle>::first);
        const bool shaped = row.sign && drawn != m_signs.end(), textured = row.sign && !shaped && effect.icon.size();
        if (row.sign)
        {
            row.drawn->Show(shaped);
            row.sign->Show(textured);
        }
        if (shaped)
            row.drawn->style = drawn->second;
        if (textured)
        {
            row.sign->InitTexture(effect.icon.c_str());
            row.sign->SetTextureColor(effect.color);
            row.sign->m_stat_hint_text = effect.words;
        }

        // in a line the sign stands for the name; with neither a sign nor a number the words are all there is
        const shared_str& text = m_flow && (shaped || textured || effect.value.size()) ? effect.value : effect.words;
        if (row.value)
        {
            row.value->SetText(text.c_str());
            if (m_flow)
                row.value->SetTextColor(item_tone_color(effect.good > 0 ? ui::Tone::Good : effect.good < 0 ? ui::Tone::Bad : ui::Tone::Plain, true));
        }
        Place(row, text.size() != 0);
    }
    return End();
}
