// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIRankingWnd.h"

#include "xrInterface/Model/Items.h"
#include "xrInterface/Views/Items/UICharacterInfo.h"
#include "xrInterface/Views/Items/UIItemPicture.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/PdaRanksData.h"
#include "xrInterface/Views/Pda/UIAchievements.h"
#include "xrInterface/Views/Pda/UIRankFaction.h"
#include "xrInterface/Views/Pda/UIRankingsCoC.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "xrUICore/Windows/UIFrameWindow.h"

bool CUIRankingWnd::Init()
{
    if (!m_xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "pda_ranking.xml", false))
        return false;
    CUIXmlInit::InitWindow(m_xml, "main_wnd", 0, this);

    if (!UIHelper::CreateFrameWindow(m_xml, "background", this, false))
        std::ignore = UIHelper::CreateFrameLine(m_xml, "background", this, false);
    std::ignore = UIHelper::CreateStatic(m_xml, "center_background", this, false);
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "down_background", this, false);
    if (CUIStatic* const caption = UIHelper::CreateStatic(m_xml, "center_caption", this, false))
    {
        const shared_str rest = StringTable().translate("ui_ranking_center_caption");
        const xr_string words = xr_string(caption->GetText()) + rest.c_str();
        caption->SetText(words.c_str());
    }

    InitPlayer();
    InitDeeds();

    std::ignore = UIHelper::CreateStatic(m_xml, "fraction_static", this, false);
    std::ignore = UIHelper::CreateFrameLine(m_xml, "fraction_line1", this, false);
    std::ignore = UIHelper::CreateFrameLine(m_xml, "fraction_line2", this, false);
    m_factions = InitList<CUIRankFaction>("fraction_list", "fraction_list:fraction_stand_wnd",
        [this](CUIRankFaction& row, const int number) {
            const auto& factions = ui::ranks().factions;
            if (size_t(number) >= factions.Size())
                return;
            const ui::FactionStanding& faction = factions[number];
            const auto stood = std::ranges::find(m_stood, faction.id, &std::pair<shared_str, int>::first);
            row.Show(faction, number + 1, stood != m_stood.end() ? stood->second - number : 0);
        });

    m_beast_back = UIHelper::CreateStatic(m_xml, "monster_icon_back", this, false);
    m_beast = UIHelper::CreateStatic(m_xml, "monster_icon", this, false);
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "monster_background", this, false);
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "monster_over", this, false);
    std::ignore = UIHelper::CreateStatic(m_xml, "favorite_weapon_back", this, false);
    if (m_xml.NavigateToNode("favorite_weapon_icon"))
    {
        m_weapon = xr_new<CUIItemIcon>("favorite_weapon_icon");
        m_weapon->SetAutoDelete(true);
        AttachChild(m_weapon);
        CUIXmlInit::InitStatic(m_xml, "favorite_weapon_icon", 0, m_weapon);
    }
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "favorite_weapon_ramka", this, false);
    std::ignore = UIHelper::CreateFrameWindow(m_xml, "favorite_weapon_over", this, false);

    std::ignore = UIHelper::CreateFrameWindow(m_xml, "achievements_background", this, false);
    m_feats = InitList<CUIAchievements>("achievements_wnd", "achievements_itm",
        [](CUIAchievements& row, const int number) {
            const auto& feats = ui::ranks().feats;
            if (size_t(number) < feats.Size())
                row.Show(feats[number]);
        });

    std::ignore = UIHelper::CreateFrameWindow(m_xml, "coc_ranking_background", this, false);
    m_people = InitList<CUIRankingsCoC>("coc_ranking_wnd", "coc_ranking_itm",
        [](CUIRankingsCoC& row, const int number) { row.Show(ui::ranks().row(number)); });
    if (CUIWindow* const place = UIHelper::CreateNormalWindow(m_xml, "coc_ranking_wnd_actor", this, false))
    {
        m_own = xr_new<CUIRankingsCoC>();
        m_own->SetAutoDelete(true);
        place->AttachChild(m_own);
        m_own->Init(m_xml, "coc_ranking_itm_actor");
    }

    const auto hint = [this](const pcstr path) -> CUIPdaHint* {
        if (!m_xml.NavigateToNode(path))
            return nullptr;
        auto* const made = xr_new<CUIPdaHint>();
        made->SetAutoDelete(true);
        AttachChild(made);
        made->Init(m_xml, path);
        return made;
    };
    m_feat_hint = hint("achievements_itm:hint_wnd");
    m_rank_hint = hint("coc_ranking_itm:hint_wnd");
    if (m_xml.NavigateToNode("rank_card"))
    {
        m_card = xr_new<CUIRankCard>();
        m_card->SetAutoDelete(true);
        AttachChild(m_card);
        m_card->Init(m_xml, "rank_card");
    }

    ui::Ranks& ranks = ui::ranks();
    m_binder.Watch(ranks.player, [this] { ShowPlayer(); });
    m_binder.Watch(ranks.money, [this] { pda::write(m_money, ui::ranks().money.Get()); });
    m_binder.Watch(ranks.deeds, [this] { ShowDeeds(); });
    m_binder.Watch(ranks.feats, [this] {
        if (m_feats)
            m_feats->Fill(int(ui::ranks().feats.Size()));
    });
    m_binder.Watch(ranks.counted, [this] { ShowPeople(); });
    m_binder.Watch(ranks.own, [this] {
        if (m_own)
            m_own->Show(ui::ranks().own.Get());
    });
    m_binder.Watch(ranks.factions, [this] { ShowFactions(); });
    m_binder.Watch(ranks.beast, [this] { ShowTrophies(); });
    m_binder.Watch(ranks.weapon, [this] { ShowTrophies(); });
    return true;
}

template <typename Row, typename ShowRow>
CUIRows* CUIRankingWnd::InitList(const pcstr list, const pcstr row, ShowRow&& show)
{
    if (!m_xml.NavigateToNode(list) || !m_xml.NavigateToNode(row))
        return nullptr;
    auto* const rows = xr_new<CUIRows>();
    rows->SetAutoDelete(true);
    AttachChild(rows);
    rows->InitRows(m_xml, list);
    rows->SetRows(
        [this, path = shared_str(row)]() -> CUIWindow* {
            auto* const made = xr_new<Row>();
            made->Init(m_xml, path.c_str());
            return made;
        },
        [show = std::forward<ShowRow>(show)](CUIWindow& window, const int number) {
            show(static_cast<Row&>(window), number);
        });
    return rows;
}

void CUIRankingWnd::InitPlayer()
{
    m_player.Init(m_xml, "player", this);
    // The layouts with the money keep the person in the window of the characters.
    if (m_xml.NavigateToNode("actor_ch_info") && m_xml.NavigateToNode("money_caption"))
    {
        m_character = xr_new<CUICharacterInfo>();
        m_character->SetAutoDelete(true);
        AttachChild(m_character);
        m_character->InitCharacterInfo(&m_xml, "actor_ch_info");
        std::ignore = UIHelper::CreateFrameWindow(m_xml, "actor_icon_over", this, false);
    }
    CUIStatic* const caption = UIHelper::CreateStatic(m_xml, "money_caption", this, false);
    m_money = UIHelper::CreateStatic(m_xml, "money_value", this, false);
    if (caption && m_money)
    {
        caption->AdjustWidthToText();
        m_money->SetWndPos(
            {caption->GetWndPos().x + caption->GetWidth() + g_pda_ranks->money_gap, caption->GetWndPos().y});
    }
}

void CUIRankingWnd::InitDeeds()
{
    const XML_NODE root = m_xml.GetLocalRoot();
    const XML_NODE node = m_xml.NavigateToNode("stat_info", 0);
    if (!node)
        return;
    m_xml.SetLocalRoot(node);
    const int count = m_xml.GetNodesNum(node, "stat");
    const bool placed = m_xml.NavigateToNode("stat_value"); // the numbers have places of their own
    const u32 color = CUIXmlInit::GetColor(m_xml, "value", 0, 0xFFFFFFFF);
    for (int i = 0; i < count; ++i)
    {
        CUIStatic* const caption = UIHelper::CreateStatic(m_xml, "stat", i, this);
        CUIStatic* value;
        if (placed)
            value = UIHelper::CreateStatic(m_xml, "stat_value", i, this, false);
        else
        {
            value = UIHelper::CreateStatic(m_xml, "stat", i, this);
            caption->AdjustWidthToText();
            value->SetWndPos(
                {caption->GetWndPos().x + caption->GetWidth() + g_pda_ranks->deed_gap, caption->GetWndPos().y});
            value->SetTextColor(color);
        }
        if (value)
            value->TextItemControl()->SetColoringMode(true);
        m_deeds.push_back(value);
    }
    m_xml.SetLocalRoot(root);
}

void CUIRankingWnd::Show(const bool status)
{
    inherited::Show(status);
    if (!status)
        return;
    const auto& factions = ui::ranks().factions;
    m_stood.clear();
    for (size_t i = 0; i < factions.Size(); ++i)
        m_stood.emplace_back(factions[i].id, int(i));
    ui::ranks().ask(int(m_deeds.size()), m_character && m_money);
    ui::ranks().Expire();
}

void CUIRankingWnd::Update()
{
    m_binder.Show(ui::ranks());
    inherited::Update();
    ShowHints();
}

void CUIRankingWnd::ShowPlayer()
{
    const ui::PersonView& player = ui::ranks().player.Get();
    m_player.Show(&player);
    if (m_character && player.id != ui::PersonView::Nobody)
        m_character->InitCharacter(player.id);
}

void CUIRankingWnd::ShowDeeds()
{
    const xr_vector<shared_str>& deeds = ui::ranks().deeds.Get();
    for (size_t i = 0; i < m_deeds.size(); ++i)
        pda::write(m_deeds[i], i < deeds.size() ? deeds[i] : shared_str());
}

void CUIRankingWnd::ShowPeople()
{
    if (m_people)
        m_people->Fill(ui::ranks().people.Get());
}

void CUIRankingWnd::ShowFactions()
{
    if (m_factions)
        m_factions->Fill(int(ui::ranks().factions.Size()));
}

void CUIRankingWnd::ShowTrophies()
{
    const ui::Ranks& ranks = ui::ranks();
    pda::show_picture(m_beast_back, ranks.beast_back.Get());
    pda::show_picture(m_beast, ranks.beast.Get());
    if (!m_weapon)
        return;
    const std::optional<ui::ItemView> weapon = ui::items().of_section(ranks.weapon.Get());
    m_weapon->SetVisible(weapon.has_value());
    if (weapon)
        m_weapon->Show(*weapon);
}

void CUIRankingWnd::ShowHints()
{
    // The rows are the same windows for whoever is in them, so the number says it too.
    const int feat = m_feats ? m_feats->Hovered() : -1;
    const int rank = m_people && feat < 0 ? m_people->Hovered() : -1;
    const bool hand = feat < 0 && rank < 0 && m_player.hand && m_player.hand->CursorOverWindow();
    const CUIWindow* const over = feat >= 0 ? m_feats->Row(feat) :
        rank >= 0                           ? m_people->Row(rank) :
        hand                                ? m_player.hand :
                                              nullptr;
    const int number = feat >= 0 ? feat : rank;
    if (over == m_told && number == m_told_number)
        return;
    m_told = over;
    m_told_number = number;

    if (m_feat_hint)
        m_feat_hint->Tell(feat >= 0 ? over : nullptr,
            feat >= 0 ? static_cast<const CUIAchievements*>(over)->Untold() : shared_str());
    const std::optional<ui::RankCard> card = m_card && rank >= 0 ? ui::ranks().card(rank) : std::nullopt;
    if (card)
        m_card->Tell(*card, *over);
    else if (m_card)
        m_card->SetVisible(false);
    if (m_rank_hint && hand)
        m_rank_hint->Tell(over, ui::ranks().player.Get().reputation_words);
    else if (m_rank_hint)
        m_rank_hint->Tell(rank >= 0 && !card ? over : nullptr,
            rank >= 0 ? static_cast<const CUIRankingsCoC*>(over)->Hint() : shared_str());
}
