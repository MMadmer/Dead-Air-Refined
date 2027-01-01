#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/UIMessages.h"

class CUIXml;

class CUICheckButton;

class CUIMapFilters final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    enum eSpotsFilter
    {
        Treasures,
        QuestNpcs,
        SecondaryTasks,
        PrimaryObjects,

        Filter_Count
    };

private:
    std::array<CUICheckButton*, Filter_Count> m_filters{};
    bool m_activated{};

public:
    CUIMapFilters();

    bool Init(CUIXml& xml);

    void Reset() override;

    bool Activate(bool activate);
    [[nodiscard]] bool IsActivated() const { return m_activated; }

    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;

    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;

    // The boxes follow what the maps show; what has no box in the layout stays as it is when the player chooses.
    void Tick(const ui::MarksShown& shown);
    [[nodiscard]] ui::MarksShown Chosen(ui::MarksShown shown) const;

    pcstr GetDebugType() override { return "CUIMapFilters"; }

private:
    CUICheckButton* GetSelectedFilter() const;
};

