// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Items/UIItemInfo.h"

#include "xrInterface/Views/Items/UIItemFacts.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Items/UIOutfitInfo.h"
#include "xrInterface/Views/Items/UIWpnParams.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrCore/Tuning.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Windows/UIFrameWindow.h"
#include "xrUICore/XML/xrUIXmlParser.h"

// What is told of a thing: the words, and under them each list of the description after its sign.
class CUIItemStory final : public CUIWindow
{
public:
    CUIItemStory() : CUIWindow("story") {}

    bool Init(CUIXml& xml)
    {
        if (!xml.NavigateToNode("story", 0))
            return false;
        CUIXmlInit::InitWindow(xml, "story", 0, this);
        m_rule.Init(xml, "story", "prop_line", *this);
        m_words = UIHelper::CreateStatic(xml, "story:words", this, false);
        m_words_gap = xml.ReadAttribFlt("story", 0, "words_gap", 0.f);
        m_note = UIHelper::CreateNormalWindow(xml, "story:note", this, false);
        if (m_note)
        {
            m_note_gap = xml.ReadAttribFlt("story", 0, "note_gap", 0.f);
            m_note_sign = UIHelper::CreateShape(xml, "story:note:sign", m_note);
            m_note_words = UIHelper::CreateStatic(xml, "story:note:words", m_note);
            m_note->Show(false);
        }
        return true;
    }

    // False: nothing is told.
    bool ShowStory(const ui::ItemCard& card)
    {
        const float width = GetWidth();
        m_rule.Stretch(width);
        float y = m_rule.Below();
        const bool words = m_words && !card.story.empty();
        if (m_words)
            m_words->Show(words);
        if (words)
        {
            m_words->SetWidth(width);
            m_words->SetText(card.story.c_str());
            m_words->AdjustHeightToText();
            m_words->SetWndPos({m_words->GetWndPos().x, y});
            y += m_words->GetHeight() + m_words_gap;
        }

        const size_t notes = m_note ? card.notes.size() : 0;
        for (size_t i = 0; i < std::max(notes, m_notes.size()); ++i)
        {
            SNote& row = NoteAt(i);
            row.sign->Show(false);
            row.words->Show(i < notes);
            if (i >= notes)
                continue;
            const ui::ItemNote& note = card.notes[i];
            float x = 0.f;
            if (SUIShapeStyle::Kind kind; note.sign.size() && UIShape::FindKind(note.sign.c_str(), kind))
            {
                const Fvector2 at = m_note_sign->GetWndPos();
                row.sign->Show(true);
                row.sign->SetWndPos({at.x, y + at.y});
                row.sign->style.Edit().kind = kind;
                x = m_note_words->GetWndPos().x;
            }
            row.words->SetWidth(width - x);
            row.words->SetText(note.words.c_str());
            row.words->AdjustHeightToText();
            row.words->SetWndPos({x, y});
            y += row.words->GetHeight() + m_note_gap;
        }
        SetHeight(y);
        return words || notes;
    }

    pcstr GetDebugType() override { return "CUIItemStory"; }

private:
    struct SNote
    {
        CUIShape* sign;
        CUIStatic* words;
    };

    SNote& NoteAt(const size_t index)
    {
        while (m_notes.size() <= index)
        {
            auto* const sign = xr_new<CUIShape>();
            sign->SetAutoDelete(true);
            sign->style = m_note_sign->style;
            sign->SetWndSize(m_note_sign->GetWndSize());
            AttachChild(sign);
            CUIStatic* const words = item_text_like(*m_note_words, *this);
            words->SetTextComplexMode(true);
            m_notes.push_back({sign, words});
        }
        return m_notes[index];
    }

    CUIItemRule m_rule;
    CUIStatic* m_words{};
    // the look of a list
    CUIWindow* m_note{};
    CUIShape* m_note_sign{};
    CUIStatic* m_note_words{};
    xr_vector<SNote> m_notes;
    float m_words_gap{}, m_note_gap{};
};

namespace
{
// configs\engine\item_look.ltx
struct CardLook
{
    int delay, weight_digits;
    float bottom, least, screen_margin, gap, picture_cell;

    void Read(const Tuning::Section& in)
    {
        in(delay, "delay", 0);
        in(weight_digits, "weight_digits", 0);
        in(bottom, "bottom");
        in(least, "least");
        in(screen_margin, "screen_margin");
        in(gap, "gap");
        in(picture_cell, "picture_cell");
    }
};
const Tuning::Table<CardLook> g_card_look{"engine_item_look"};

// The part of a layout, or nothing where the layout has no node of it.
template <class Block, class Init>
std::unique_ptr<Block> part_of_card(std::unique_ptr<Block> block, Init&& init)
{
    return init(*block) ? std::move(block) : nullptr;
}
} // namespace

CUIItemInfo::CUIItemInfo() : CUIWindow("CUIItemInfo"), delay(u32(g_card_look->delay)) {}
CUIItemInfo::~CUIItemInfo() = default;

bool CUIItemInfo::InitItemInfo(const pcstr xml_name)
{
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, xml_name);
    if (xml.GetNodesNum(xml.GetRoot(), nullptr, false) == 0)
        return false;

    if (xml.NavigateToNode("main_frame", 0))
    {
        CUIXmlInit::InitWindow(xml, "main_frame", 0, this);
        delay = u32(xml.ReadAttribInt("main_frame", 0, "delay", g_card_look->delay));
    }
    m_width = GetWidth();
    m_bottom = xml.ReadAttribFlt("main_frame", 0, "bottom", g_card_look->bottom);
    m_least = xml.ReadAttribFlt("main_frame", 0, "least", g_card_look->least);
    m_height_most = UI_BASE_HEIGHT - g_card_look->screen_margin;
    m_background = UIHelper::CreateFrameWindow(xml, "background_frame", this, false);

    m_name = UIHelper::CreateStatic(xml, "static_name", this, false);
    m_follow_name = m_name && xml.ReadAttribInt("static_name", 0, "complex_desc", 0) == 1;
    m_in_row = m_name && xml.ReadAttribInt("static_name", 0, "in_row", 0) == 1;
    m_part_gap = xml.ReadAttribFlt("static_name", 0, "part_gap", 0.f);
    m_name_width = m_name ? m_name->GetWidth() : 0.f;

    m_weight = UIHelper::CreateStatic(xml, "static_weight", this, false);
    m_weight_y = m_weight ? m_weight->GetWndPos().y : 0.f;
    m_weight_sign = UIHelper::CreateStatic(xml, "static_weight_sign", this, false);
    m_sign_gap = xml.ReadAttribFlt("static_weight_sign", 0, "gap", 0.f);
    m_cost = UIHelper::CreateStatic(xml, "static_cost", this, false);
    m_tip = UIHelper::CreateStatic(xml, "static_no_trade", this, false);

    if (xml.NavigateToNode("descr_list", 0))
    {
        m_condition = part_of_card(std::make_unique<CUIConditionParams>(), [&](auto& part) { return part.InitFromXml(xml); });
        m_weapon = part_of_card(std::make_unique<CUIWpnParams>(), [&](auto& part) { return part.InitFromXml(xml); });
        m_armour = part_of_card(std::make_unique<CUIOutfitInfo>(), [&](auto& part) { return part.InitFromXml(xml); });
        m_worth = part_of_card(std::make_unique<CUIItemFacts>("af_params"), [&](auto& part) { return part.InitFacts(xml, "af_params"); });
        m_effect = part_of_card(std::make_unique<CUIItemFacts>("booster_params"), [&](auto& part) { return part.InitFacts(xml, "booster_params"); });
        m_story = part_of_card(std::make_unique<CUIItemStory>(), [&](auto& part) { return part.Init(xml); });

        // the properties of upgrades look the same in every card
        CUIXml looks;
        CUIXml* const effects = xml.NavigateToNode("upgrade_info:properties", 0) ? &xml :
            looks.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "actor_menu_item.xml", false) ? &looks : nullptr;
        if (effects)
        {
            m_upgrades = part_of_card(std::make_unique<CUIItemFacts>("upgrades"),
                [&](auto& part) { return part.InitEffects(*effects, "upgrade_info:properties"); });
        }

        m_list = xr_new<CUIScrollView>();
        m_list->SetAutoDelete(true);
        AttachChild(m_list);
        CUIXmlInit::InitScrollView(xml, "descr_list", 0, m_list);
        m_list_width = m_list->GetWidth();
        m_fits = xml.ReadAttribInt("descr_list", 0, "fit_to_height", 0) == 1;

        if (!m_story && xml.ReadAttribInt("descr_list", 0, "only_text_info", 1))
        {
            u32 color{};
            CGameFont* font{};
            CUIXmlInit::InitFont(xml, "descr_list:font", 0, color, font);
            m_text = std::make_unique<CUIStatic>("Description");
            m_text->SetTextColor(color);
            m_text->SetFont(font);
            m_text->SetTextComplexMode(true);
        }
    }

    if (xml.NavigateToNode("image_static", 0))
    {
        m_picture = xr_new<CUIItemIcon>("Item Image");
        m_picture->SetAutoDelete(true);
        AttachChild(m_picture);
        CUIXmlInit::InitStatic(xml, "image_static", 0, m_picture);
    }

    CUIXmlInit::InitAutoStaticGroup(xml, "auto", 0, this);
    inherited::Show(false);
    return true;
}

void CUIItemInfo::Show(const u16 id, const u16 compare, const u32 price, const pcstr trade_tip, const std::span<const u16> pile)
{
    const u32 state = ui::item_details().state(id);
    if (IsShown() && id == m_id && compare == m_compare && price == m_price && m_trade_tip == trade_tip && state == m_state &&
        std::ranges::equal(pile, m_pile))
        return;
    m_id = id;
    m_compare = compare;
    m_price = price;
    m_trade_tip = trade_tip;
    m_pile.assign(pile.begin(), pile.end());
    Ask();
}

void CUIItemInfo::Show(const shared_str& section)
{
    if (const std::optional<ui::ItemCard> card = ui::item_details().card_of_section(section))
        Show(*card);
    else
        Hide();
}

void CUIItemInfo::Show(const ui::ItemCard& card, const u32 price, const pcstr trade_tip)
{
    m_id = ui::ItemView::NoObject;
    m_price = price;
    m_trade_tip = trade_tip;
    Fill(card);
}

void CUIItemInfo::Hide()
{
    m_id = ui::ItemView::NoObject;
    m_pristine = false;
    inherited::Show(false);
}

void CUIItemInfo::SetPristine(const bool pristine)
{
    if (!Change(m_pristine, pristine) || shown() == ui::ItemView::NoObject)
        return;
    Ask();
}

void CUIItemInfo::Update()
{
    inherited::Update();
    if (m_id == ui::ItemView::NoObject)
        return;
    // the thing may be fired, repaired or taken away meanwhile
    if (ui::item_details().state(m_id) != m_state)
        Ask();
}

void CUIItemInfo::Ask()
{
    m_state = ui::item_details().state(m_id);
    const ui::ItemAsk ask{.id = m_id, .compare = m_compare, .pristine = m_pristine, .pile = m_pile};
    if (const std::optional<ui::ItemCard> card = m_state ? ui::item_details().card(ask) : std::nullopt)
        Fill(*card);
    else
        Hide();
}

bool CUIItemInfo::Scroll(const float by)
{
    if (!m_list || !IsShown())
        return false;
    const float was = m_list->Scrolled();
    m_list->ScrollAt({}, by);
    return m_list->Scrolled() != was;
}

float CUIItemInfo::ShowHead(const ui::ItemCard& card, const float wider)
{
    float below = 0.f;
    if (m_name)
    {
        m_name->SetWidth(m_name_width + wider);
        m_name->SetText(card.item.name.c_str());
        m_name->AdjustHeightToText();
        below = m_name->GetWndPos().y + m_name->GetHeight();
    }
    if (m_weight)
        m_weight->SetText((ui::decimal(card.weight, g_card_look->weight_digits) + " " + StringTable().translate("st_kg").c_str()).c_str());
    const bool priced = m_cost && m_price != u32(-1);
    if (m_cost)
    {
        m_cost->Show(priced);
        if (priced)
            m_cost->SetText(ui::sum_words(m_price).c_str());
    }

    if (m_in_row)
    {
        // from the right: the weight after its sign, then the price
        const float left = m_name->GetWndPos().x, right = left + m_name->GetWidth();
        const float sign = m_weight && m_weight_sign ? m_weight_sign->GetWidth() + m_sign_gap : 0.f;
        float needs = 0.f;
        for (CUIStatic* const part : {m_weight, priced ? m_cost : nullptr})
        {
            if (!part)
                continue;
            part->AdjustWidthToText();
            needs += part->GetWidth() + (part == m_weight ? sign : 0.f) + m_part_gap;
        }
        const bool under = item_text_width(*m_name) + needs > m_name->GetWidth();
        const float y = under ? below : m_weight_y;
        float at = under ? left + needs - m_part_gap : right;
        for (CUIStatic* const part : {m_weight, priced ? m_cost : nullptr})
        {
            if (!part)
                continue;
            part->SetWndPos({at - part->GetWidth(), y});
            at -= part->GetWidth();
            if (part == m_weight && m_weight_sign)
            {
                m_weight_sign->SetWndPos({at - sign, y + (part->GetHeight() - m_weight_sign->GetHeight()) * 0.5f});
                at -= sign;
            }
            at -= m_part_gap;
        }
        below = std::max(below, m_weight ? y + m_weight->GetHeight() : 0.f);
    }
    else
    {
        if (m_follow_name)
        {
            for (CUIStatic* const part : {m_weight, m_cost})
            {
                if (part)
                    part->SetWndPos({part->GetWndPos().x, below + g_card_look->gap});
            }
        }
        if (m_weight)
            below = m_weight->GetWndPos().y + m_weight->GetHeight();
    }

    if (m_tip)
    {
        const bool said = m_trade_tip.size() != 0;
        m_tip->Show(said);
        if (said)
        {
            m_tip->SetWidth(m_name_width + wider);
            m_tip->SetText(StringTable().translate(m_trade_tip).c_str());
            m_tip->AdjustHeightToText();
            m_tip->SetWndPos({m_tip->GetWndPos().x, below + g_card_look->gap});
            below = m_tip->GetWndPos().y + m_tip->GetHeight();
        }
    }
    return below + g_card_look->gap;
}

void CUIItemInfo::Fill(const ui::ItemCard& card)
{
    // The card may be put into a place of another width: all that is in it stretches.
    const float wider = GetWidth() - m_width;
    const float top = ShowHead(card, wider);

    if (m_list)
    {
        m_list->SetWndPos({m_list->GetWndPos().x, top});
        m_list->SetWidth(m_list_width + wider);
        m_list->Clear();
        const float width = m_list->GetDesiredChildWidth();
        if (m_text && !card.text.empty())
        {
            m_text->SetWidth(width);
            m_text->SetText(card.text.c_str());
            m_text->AdjustHeightToText();
            m_list->AddWindow(m_text.get(), false);
        }

        using Kind = ui::ItemCard::Kind;
        if (card.kind == Kind::Weapon && m_weapon)
        {
            m_weapon->SetWidth(width);
            m_weapon->ShowWeapon(card);
            m_list->AddWindow(m_weapon.get(), false);
        }
        else if (card.kind == Kind::Armour && m_armour)
        {
            m_armour->SetWidth(width);
            m_armour->ShowArmour(card);
            m_list->AddWindow(m_armour.get(), false);
        }
        else if (card.kind == Kind::Plain && !card.scales.empty() && m_condition)
        {
            m_condition->SetWidth(width);
            m_condition->ShowScales(card.scales);
            m_list->AddWindow(m_condition.get(), false);
        }
        if (CUIItemFacts* const facts = card.facts.empty() ? nullptr : card.kind == Kind::Worth ? m_worth.get() : m_effect.get())
        {
            facts->SetWidth(width);
            if (facts->ShowFacts(card.facts))
                m_list->AddWindow(facts, false);
        }
        if (m_upgrades && !card.upgrades.empty())
        {
            m_upgrades->SetWidth(width);
            if (m_upgrades->ShowEffects(card.upgrades))
                m_list->AddWindow(m_upgrades.get(), false);
        }
        if (m_story)
        {
            m_story->SetWidth(width);
            if (m_story->ShowStory(card))
                m_list->AddWindow(m_story.get(), false);
        }

        if (m_fits)
        {
            const float room = m_height_most - top - m_bottom;
            m_list->SetHeight(std::min(m_list->GetPadSize().y, std::max(room, 0.f)));
            m_list->ForceUpdate();
            SetWndSize({std::max(m_least, GetWidth()), std::max(m_least, top + m_list->GetHeight() + m_bottom)});
        }
        m_list->ScrollToBegin();
    }
    if (m_background)
        m_background->SetWndSize(GetWndSize());

    if (m_picture)
    {
        // a cell of the sheet is so many units high
        const float cell = g_card_look->picture_cell;
        m_picture->Show(card.item);
        m_picture->SetWndSize({float(card.item.size.x) * cell * UI().get_current_kx(), float(card.item.size.y) * cell});
    }
    inherited::Show(true);
}
