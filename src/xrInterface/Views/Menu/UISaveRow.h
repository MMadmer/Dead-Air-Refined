// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Menu.h"
#include "xrUICore/Windows/UIWindow.h"

class CUISaveShot;
class CUIStatic;
class CUIXml;

// What a row of a list says of a save: its picture, its name, the level, the day and the hour. The script puts it into its
// CUIListBoxItem. The rest than the name comes while it is read.
class CUISaveRow final : public CUIWindow
{
public:
    CUISaveRow() : CUIWindow(CUISaveRow::GetDebugType()) {}

    // The node holds shot, name, level, date and mark; what it leaves out is not shown.
    void InitFromXml(CUIXml& xml, pcstr path);

    void SetSave(pcstr name);
    [[nodiscard]] pcstr Save() const { return xr_text(m_name); }
    [[nodiscard]] bool Damaged() const;
    // The one a question is asked about.
    void SetMarked(bool marked);

    void Update() override;

    pcstr GetDebugType() override { return "CUISaveRow"; }

private:
    void ShowLine();

    shared_str m_name;
    ui::SaveLine m_line;
    CUISaveShot* m_shot{};
    CUIStatic* m_title{};
    CUIStatic* m_level{};
    CUIStatic* m_date{};
    CUIStatic* m_mark{};
};
