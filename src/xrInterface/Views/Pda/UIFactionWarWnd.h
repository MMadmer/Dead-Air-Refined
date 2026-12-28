// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"

class CUIProgressBar;
class CUIXml;
class UIHint;
class UIWarState;

// The war of the player's faction, in the layouts that have the page.
class CUIFactionWarWnd final : public CUIPdaPage
{
    using inherited = CUIPdaPage;

public:
    explicit CUIFactionWarWnd(UIHint* hint) : CUIPdaPage("CUIFactionWarWnd"), hint_wnd(hint) {}

    bool Init();
    void Show(bool status) override;
    void Update() override;
    pcstr GetDebugType() override { return "CUIFactionWarWnd"; }

    UIHint* hint_wnd;

private:
    static constexpr size_t BonusMost = 6;

    struct Side
    {
        CUIStatic* icon{};
        CUIStatic* name{};
        CUIProgressBar* power{};
        CUIProgressBar* members{};
        CUIProgressBar* resource{};
        CUIStatic* bonus[BonusMost]{};
    };

    // `name` goes into the names of the nodes: our, enemy.
    void InitSide(CUIXml& xml, Side& side, pcstr name);
    void ShowWar();
    void ShowSide(const Side& side, const ui::FactionStanding& faction);
    void ShowStates(const ui::FactionStanding& faction);

    ui::Binder m_binder;
    Side m_our, m_enemy;
    CUIStatic* m_target{};
    CUIStatic* m_target_words{};
    xr_vector<CUIWindow*> m_war; // what is seen only while there is a war

    CUIWindow* m_states_row{};
    UIWarState* m_states[ui::FactionStanding::WarStates]{};
    float m_states_gap{}, m_states_center{};
};
