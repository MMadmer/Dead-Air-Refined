// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrUICore/XML/xrUIXmlParser.h"

class CUICharacterInfo;
class CUIItemIcon;
class CUIRankCard;
class CUIRankingsCoC;
class CUIRows;

// The page of the ranks: the player with his numbers, his achievements and the rating of the Zone.
class CUIRankingWnd final : public CUIPdaPage
{
    using inherited = CUIPdaPage;

public:
    CUIRankingWnd() : CUIPdaPage("CUIRankingWnd") {}

    bool Init();
    void Update() override;
    void Show(bool status) override;
    pcstr GetDebugType() override { return "CUIRankingWnd"; }

private:
    void InitPlayer();
    void InitDeeds();
    template <typename Row, typename ShowRow>
    CUIRows* InitList(pcstr list, pcstr row, ShowRow&& show);
    void ShowPlayer();
    void ShowDeeds();
    void ShowPeople();
    void ShowFactions();
    void ShowTrophies();
    // The words about what the cursor stands on.
    void ShowHints();

    CUIXml m_xml;
    ui::Binder m_binder;

    CUICharacterInfo* m_character{};
    SPersonParts m_player;
    CUIStatic* m_money{};
    xr_vector<CUIStatic*> m_deeds;

    CUIRows* m_feats{};
    CUIRows* m_people{};
    CUIRankingsCoC* m_own{};
    CUIRows* m_factions{};
    // Where each faction stood when the page was opened.
    xr_vector<std::pair<shared_str, int>> m_stood;
    CUIStatic* m_beast{};
    CUIStatic* m_beast_back{};
    CUIItemIcon* m_weapon{};

    CUIPdaHint* m_feat_hint{};
    CUIPdaHint* m_rank_hint{};
    CUIRankCard* m_card{};
    const CUIWindow* m_told{}; // whom the words are about; compared only
    int m_told_number{-1};
};
