// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/ViewModel.h"
#include "xrUICore/Windows/UIWindow.h"

class CUICommunityPanel;
class CUIStatic;

// What the main menu shows beside its lines, whatever layout and script a mod gives them: the links, the version and the one
// line about an installation that lacks files or no longer updates itself (ui_menu_corner.xml).
class CUIMenuCorner final : public CUIWindow
{
public:
    CUIMenuCorner();

    void Update() override;

    pcstr GetDebugType() override { return "CUIMenuCorner"; }

private:
    void ShowLine();

    CUICommunityPanel* m_links;
    CUIStatic* m_notice;
    CUIStatic* m_alarm;
    ui::Binder m_shown;
};
