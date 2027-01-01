// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Mods.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Services/UIModsGrid.h"
#include "xrUICore/UIMessages.h"

class CUIButton;
class CUIComboBox;
class CUIEditBox;
class CUIModsPage;
class CUIModsPrompt;
class CUIModsReview;
class CUIModsTags;
class CUIXml;

// A module's name, description or author as the interface shows it.
xr_string ModsDisplayText(const xr_string& text);

// The Mods menu: the installed modules, and the Mod Browser over the mod catalog - one grid of pictures and one page
// for both, with the same rating and reviews. Behaviour: docs/dead-air/MOD_UPDATES.md 4 and
// docs/dead-air/MOD_CATALOG.md 14.
class CUIModsWnd final : public CUIDialogWnd
{
    using inherited = CUIDialogWnd;

public:
    explicit CUIModsWnd(ui::Mods& model = ui::mods());
    ~CUIModsWnd() override;

    bool Init();
    void Show(bool status) override;
    void Update() override;
    void Draw() override;
    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboardAction) override;
    CUIWindow* PadEntry() override;
    pcstr BackWords() const override;
    pcstr GetDebugType() override { return "CUIModsWnd"; }

    // xms_mods <command>: what a click does, for the console and QA; the open window runs it on
    // its next frame. "help" lists the commands.
    static void Queue(pcstr command);

private:
    void OpenList(bool browser);
    void ShowTags(bool shown);
    // What the lists and the state of the catalog leave on the screen.
    void ShowParts();
    void ShowModes();
    void ShowOrders();
    void ShowTagsWord();
    void ShowActWords();
    void Press(size_t what);
    void PressPrimary();

    void AskInstall(const xr_string& id);
    void AskUpdate(const xr_string& id);
    void AskUpdateAll();
    void AskRemove(const xr_string& id);
    void AskProtection();
    void AskKey(const xr_string& id);
    void AskRestart();
    void OnReviewSent();

    void RunCommand(const xr_string& command);
    void PressByName(const xr_string& name);
    void LogState() const;

    ui::Mods& m_model;
    ui::Binder m_binder;
    std::unique_ptr<CUIXml> m_xml; // cards, tags and reviews are made of it as they come

    CUIButton* m_tabs[2]{}; // the installed, the browser
    CUIStatic* m_protect{}; // a check, or a button of an older layout
    CUIStatic* m_versions{};
    CUIButton* m_updateAll{};
    CUIButton* m_back{};

    CUIWindow* m_toolbar{};
    CUIEditBox* m_search{};
    CUIStatic* m_searchHint{};
    CUIButton* m_searchClear{};
    CUIComboBox* m_sort{};
    CUIButton* m_tagsButton{};
    CUIModsTags* m_tags{};
    CUIStatic* m_stored{}; // the catalog is a copy of the last time
    xr_string m_words; // what was searched for last

    CUIModsGrid m_grid;
    CUIModsPage* m_page{};
    CUIStatic* m_listStatus{};

    CUIWindow* m_catalog{}; // in place of both panes while there is no catalog
    CUIWindow* m_catalogCross{};
    CUIStatic* m_catalogText{};
    CUIStatic* m_catalogReason{};
    CUIProgressBar* m_catalogScale{};
    CUIButton* m_catalogRetry{};
    CUIWindow* m_pane{}; // the steel between the panes

    std::unique_ptr<CUIModsPrompt> m_prompt;
    std::unique_ptr<CUIModsReview> m_review;
    bool m_signs{}; // the bumpers beside the tabs
    u32 m_queueResume{};
};
