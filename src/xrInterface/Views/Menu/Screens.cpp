// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Menu/UIInterfaceColorsWnd.h"
#include "xrInterface/Views/Menu/UIMMShniaga.h"
#include "xrInterface/Views/Menu/UIMenuCorner.h"
#include "xrInterface/Views/Menu/UIOptionsView.h"
#include "xrInterface/Views/Menu/UISaveRow.h"
#include "xrUICore/Buttons/UICheckButton.h"
#include "xrUICore/ListBox/UIListBox.h"
#include "xrUICore/ListBox/UIListBoxItem.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
CUIWindow* make_interface_colors()
{
    auto* window = xr_new<CUIInterfaceColorsWnd>();
    if (!window->Init())
        xr_delete(window);
    return window;
}

// The rows of the options are laid by scripts; here is what stands beside them.
CUIWindow* make_options_view()
{
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_mm_opt.xml");
    auto* const view = xr_new<CUIOptionsView>();
    CUIXmlInit::InitWindow(xml, "main_dialog:view", 0, view);
    view->Look("stick");
    view->Set("inner", 0.12f);
    view->Set("outer", 0.96f);
    view->Set("curve", 1.7f);
    return view;
}

// The windows of the menu are laid by scripts: these are their layouts with something in every place.
CUIWindow* menu_window(CUIXml& xml, pcstr layout)
{
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, layout);
    auto* const window = xr_new<CUIWindow>("menu_window");
    window->SetWndSize({UI_BASE_WIDTH, UI_BASE_HEIGHT});
    UIHelper::CreateStatic(xml, "background", window);
    return window;
}

CUIWindow* make_main_menu()
{
    CUIXml xml;
    CUIWindow* const window = menu_window(xml, "ui_mm_main.xml");
    auto* const lines = xr_new<CUIMMShniaga>();
    lines->SetAutoDelete(true);
    window->AttachChild(lines);
    lines->InitShniaga(xml, "shniaga_wnd");
    auto* const corner = xr_new<CUIMenuCorner>();
    corner->SetAutoDelete(true);
    window->AttachChild(corner);
    return window;
}

CUIWindow* make_saves(pcstr layout, std::initializer_list<pcstr> buttons)
{
    CUIXml xml;
    CUIWindow* const window = menu_window(xml, layout);
    CUIStatic* const form = UIHelper::CreateStatic(xml, "form", window);
    string64 node;
    for (const pcstr button : buttons)
        UIHelper::Create3tButton(xml, strconcat(node, "form:", button), form);

    auto* const list = xr_new<CUIListBox>();
    list->SetAutoDelete(true);
    form->AttachChild(list);
    CUIXmlInit::InitListBox(xml, "form:list", 0, list);
    for (const pcstr name : {"st_dax64_save_quick 3", "st_dax64_save_auto", "st_dax64_save_sleep 12"})
    {
        auto* const item = xr_new<CUIListBoxItem>(list->GetItemHeight());
        auto* const row = xr_new<CUISaveRow>();
        row->SetAutoDelete(true);
        item->AttachChild(row);
        row->InitFromXml(xml, "save_row");
        row->SetSave(name);
        list->AddExistingItem(item);
    }
    list->SetSelectedIDX(0);
    return window;
}

CUIWindow* make_load() { return make_saves("ui_mm_load_dlg.xml", {"btn_load", "btn_delete", "btn_cancel"}); }
CUIWindow* make_save() { return make_saves("ui_mm_save_dlg.xml", {"btn_save", "btn_delete", "btn_cancel"}); }

CUIWindow* make_new_game()
{
    CUIXml xml;
    CUIWindow* const window = menu_window(xml, "ui_mm_faction_select.xml");
    CUIStatic* const dialog = UIHelper::CreateStatic(xml, "main_dialog:dialog", window);
    for (const pcstr node : {"cap_character_name", "cap_zone_speed", "loadout1:frame", "loadout1:caption", "loadout2:frame", "loadout2:caption",
             "loadout_description:list_frame", "frame_buttons"})
    {
        string64 path;
        UIHelper::CreateStatic(xml, strconcat(path, "main_dialog:", node), dialog);
    }
    for (const pcstr node : {"btn_submit", "btn_back"})
    {
        string64 path;
        UIHelper::Create3tButton(xml, strconcat(path, "main_dialog:", node), dialog);
    }
    for (const pcstr node : {"check_hardcore", "check_survival", "check_laststand_mode", "check_easy_mode", "check_good_wpn", "check_good_loot"})
    {
        string64 path;
        UIHelper::CreateCheck(xml, strconcat(path, "main_dialog:", node), dialog);
    }
    return window;
}

constexpr SScreen menu_screens[] = {
    {"main_menu", "ui_mm_main.xml", make_main_menu},
    {"load", "ui_mm_load_dlg.xml", make_load},
    {"save", "ui_mm_save_dlg.xml", make_save},
    {"new_game", "ui_mm_faction_select.xml", make_new_game},
    {"interface_colors", "ui_interface_colors.xml", make_interface_colors},
    {"options_view", "ui_mm_opt.xml", make_options_view},
};
} // namespace

extern const std::span<const SScreen> g_screens_menu;
const std::span<const SScreen> g_screens_menu{menu_screens};
