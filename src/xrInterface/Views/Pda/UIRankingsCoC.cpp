// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIRankingsCoC.h"

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/PdaRanksData.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"

void CUIRankingsCoC::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_height = GetHeight();
    m_person.Init(xml, path, this);
    m_place = UIHelper::CreateStatic(xml, pda::Node(path, "place"), this, false);
    m_points = UIHelper::CreateStatic(xml, pda::Node(path, "points"), this, false);
    m_icon = UIHelper::CreateStatic(xml, pda::Node(path, "icon"), this, false);
    m_words = UIHelper::CreateStatic(xml, pda::Node(path, "descr"), this, false);
    std::ignore = UIHelper::CreateStatic(xml, pda::Node(path, "border"), this, false);
    for (CUIStatic* const words : {m_words, m_place ? nullptr : m_person.name})
        if (words)
        {
            words->SetEllipsis(false);
            words->TextItemControl()->SetColoringMode(true);
            words->TextItemControl()->SetUseNewLineMode(true);
        }
}

void CUIRankingsCoC::Show(const ui::RankView& rank)
{
    const std::optional<ui::PersonView> person = ui::person()(rank.id);
    m_person.Show(person ? &*person : nullptr);
    pda::write(m_place, rank.place);
    pda::write(m_points, person ? pda::with_spaces(person->rank_points) : shared_str());
    // A row without a place of its own for the number has it in the name.
    if (!person || !m_place)
        pda::write(m_person.name, m_place ? rank.name : rank.numbered);
    pda::show_picture(m_icon, rank.icon);
    m_hint = rank.hint;
    if (!m_words)
        return;
    m_words->SetText(rank.words.c_str());
    m_words->AdjustHeightToText();
    SetHeight(std::max(m_height, m_words->GetHeight() + g_pda_ranks->card_room));
}

void CUIRankCard::Init(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_person.Init(xml, path, this);
    const auto part = [&](const pcstr node) { return UIHelper::CreateStatic(xml, pda::Node(path, node), this, false); };
    m_level = part("level");
    m_seen = part("seen");
    m_stalkers = part("stalkers");
    m_mutants = part("mutants");
    m_artefacts = part("artefacts");
    m_sold = part("sold");
    m_pin = pda::make_shape(xml, pda::Node(path, "pin"), this);
    SetVisible(false);
}

void CUIRankCard::Tell(const ui::RankCard& card, const CUIWindow& row)
{
    m_person.Show(card.person ? &*card.person : nullptr);
    pda::write(m_level, card.level);
    pda::write(m_seen, card.seen);
    if (m_pin)
        m_pin->SetVisible(card.level.size() != 0);
    pda::write(m_stalkers, card.stalkers);
    pda::write(m_mutants, card.mutants);
    pda::write(m_artefacts, card.artefacts);
    pda::write(m_sold, card.sold);
    SetVisible(true);
    pda::put_beside(*this, row, true);
}
