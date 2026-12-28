// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Pda/UIMarkName.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "xrInterface/Views/Pda/UITaskWnd.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
CUIPdaWnd* make_pda(const pcstr section)
{
    auto* const pda = xr_new<CUIPdaWnd>();
    pda->SetActiveSubdialog(section);
    return pda;
}

CUIWindow* make_legend()
{
    CUIPdaWnd* const pda = make_pda("eptTasks");
    if (pda->pUITaskWnd)
        pda->pUITaskWnd->Switch_ShowMapLegend();
    return pda;
}

CUIWindow* make_task_list()
{
    CUIPdaWnd* const pda = make_pda("eptTasks");
    if (pda->pUITaskWnd)
        pda->pUITaskWnd->Show_TaskListWnd(true);
    return pda;
}

CUIWindow* make_mark_name()
{
    auto* const sheet = xr_new<CUIMarkName>();
    sheet->Show(true);
    return sheet;
}

// The window itself is of a script; the sheet of paper is all it has.
CUIWindow* make_drawn_map()
{
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_itm_drawn_map.xml");
    auto* const paper = xr_new<CUIStatic>("Drawn map");
    CUIXmlInit::InitStatic(xml, "marsh", 0, paper);
    return paper;
}

constexpr SScreen pda_screens[] = {
    {"pda_map", "pda_tasks.xml", +[]() -> CUIWindow* { return make_pda("eptTasks"); }},
    {"pda_legend", "pda_tasks.xml", make_legend},
    {"pda_task_list", "pda_tasks.xml", make_task_list},
    {"pda_ranking", "pda_ranking.xml", +[]() -> CUIWindow* { return make_pda("eptRanking"); }},
    {"pda_relations", "pda_relations.xml", +[]() -> CUIWindow* { return pda::make_page("pda_relations"); }},
    {"pda_contacts", "pda_contacts.xml", +[]() -> CUIWindow* { return pda::make_page("pda_contacts"); }},
    {"pda_encyclopedia", "pda_encyclopedia.xml", +[]() -> CUIWindow* { return pda::make_page("pda_encyclopedia"); }},
    {"pda_logs", "pda_logs.xml", +[]() -> CUIWindow* { return make_pda("eptLogs"); }},
    {"pda_mark_name", "pda_mark_name.xml", make_mark_name},
    {"drawn_map", "ui_itm_drawn_map.xml", make_drawn_map},
};
} // namespace

extern const std::span<const SScreen> g_screens_pda;
const std::span<const SScreen> g_screens_pda{pda_screens};
