// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/Sources.h"

#include "xrInterface/Model/Tutorials.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "xrInterface/Views/Talk/UITalkWnd.h"

#include "interface/GameUI.h"
#include "interface/UITimeDilator.h"
#include "object/frame_systems.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/XR_IOConsole.h"

#include <optional>

namespace
{
CGameUI* scene_game() { return g_pGameLevel ? CurrentGameUI() : nullptr; }

struct STutorialPage
{
    pcstr section;
    pcstr page;
};
constexpr STutorialPage tutorial_pages[] = {
    {"pda_tasks", "eptTasks"},
    {"pda_fraction_war", "eptFractionWar"},
    {"pda_statistics", "eptStatistics"},
    {"pda_ranking", "eptRanking"},
    {"pda_logs", "eptLogs"},
};

// Whether time went slower with the PDA open before a scene took it.
std::optional<bool> s_scene_dilation;

pcstr open_scene_pda(pcstr section)
{
    CGameUI* const game = scene_game();
    if (!game)
        return nullptr;

    CUIPdaWnd& pda = game->GetPdaMenu();
    bool open = true;
    const auto page = std::ranges::find_if(tutorial_pages,
        [&](const STutorialPage& each) { return !xr_stricmp(section, each.section); });
    if (page != std::end(tutorial_pages))
        pda.SetActiveSubdialog(page->page);
    else if (!xr_stricmp(section, "pda_map"))
        pda.Show_MapWnd(true);
    else if (!xr_stricmp(section, "pda_show_second_task_wnd"))
        pda.Show_SecondTaskWnd(true);
    else
        open = false;

    if (pda.IsShown() != open)
    {
        s_scene_dilation = TimeDilator()->GetModeEnability(UITimeDilator::Pda);
        TimeDilator()->SetModeEnability(UITimeDilator::Pda, false);
        pda.ShowOrHideDialog(true);
    }
    return nullptr;
}

pcstr close_scene_pda()
{
    CGameUI* const game = scene_game();
    if (game && game->GetPdaMenu().IsShown())
        game->GetPdaMenu().HideDialog();
    if (s_scene_dilation)
        TimeDilator()->SetModeEnability(UITimeDilator::Pda, *s_scene_dilation);
    s_scene_dilation.reset();
    return nullptr;
}

pcstr go_back_from_scene()
{
    CGameUI* const game = scene_game();
    if (!game)
        return nullptr;
    if (game->GetActorMenu().IsShown())
        game->HideActorMenu();
    else if (game->GetPdaMenu().IsShown())
        game->HidePdaMenu();
    else
        Console->Execute("main_menu");
    return nullptr;
}
} // namespace

void sources::attach_tutorials()
{
    ui::Tutorials& tutorials = ui::tutorials();
    tutorials.each_frame.Set([](pureFrame* scene, bool wanted) -> pcstr
    {
        if (wanted)
            GameFrame::windows.Add(scene, GameFrame::TutorialScene);
        else
            GameFrame::windows.Remove(scene);
        return nullptr;
    });
    tutorials.in_game.Set([] { return scene_game() != nullptr; });
    tutorials.covered.Set([]
    {
        CGameUI* const game = scene_game();
        return game && (game->GetPdaMenu().IsShown() || game->GetActorMenu().IsShown() || game->TalkMenu->IsShown() ||
            game->UIChangeLevelWnd->IsShown());
    });
    tutorials.open_pda.Set(open_scene_pda);
    tutorials.close_pda.Set(close_scene_pda);
    tutorials.go_back.Set(go_back_from_scene);
}
