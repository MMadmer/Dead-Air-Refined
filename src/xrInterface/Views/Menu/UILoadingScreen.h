////////////////////////////////////////////////////////////////////////////
//  Created     : 19.06.2018
//  Authors     : Xottab_DUTY (OpenXRay project)
//                FozeSt
//                Unfainthful
//
//  Copyright (C) GSC Game World - 2018
////////////////////////////////////////////////////////////////////////////
#pragma once

#include "xrEngine/ILoadingScreen.h"
#include "xrEngine/da_loading_presenter.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Windows/UIWindow.h"

class CGameFont;
class CUIProgressBar;

class CApplication;
class CUIXmsScreenLayers;

class UILoadingScreen final : public ILoadingScreen, public CUIWindow
{
public:
    // What the console sets.
    enum : u32
    {
        flStages = 1 << 0, // the stage of the loading is written
    };
    static inline Flags32 s_options{};

private:
    Lock loadingLock;
    bool alwaysShowStage;

    CUIProgressBar* loadingProgress;
    CUIStatic* loadingProgressPercent;
    CUIStatic* loadingLogo;

    CUIStatic* loadingStage;
    CUIStatic* loadingHeader;
    CUIStatic* loadingTipNumber;
    CUIStatic* loadingTip;
    // The name of the level, where the layout has a place for it: in a typeface of its own, smaller where the name is
    // wider than its window, and drawn by a shader of a mod's where the layout names one
    CUIStatic* loadingLevel{};
    std::unique_ptr<CGameFont> m_level_font;
    shared_str m_level_face, m_level_shader;
    float m_level_size{}; // an em in units of the interface
    void ShowLevelName();

    // A module's screen, under everything else; what the layout itself has as its background gives way to it.
    CUIXmsScreenLayers* m_screen{};
    xr_vector<CUIWindow*> m_stock_background;
    // The game's start screen (ui_mm_start_screen.xml), shown in place of the rest by the first loading of a run when it
    // is the main menu's world: the game starting
    CUIWindow* m_start{};
    bool m_main_menu{}; // this loading is the main menu's world
    bool m_first{ true }; // no loading of this run has been shown yet
    bool m_starting{}; // this loading is the game's start
    xr_string m_level; // empty until it is known
    bool m_screen_waits{}; // the choice needs the level
    bool m_loading{}; // between Show(true) and Show(false)
    void ChooseScreen();

    // when the shown progress was eased last (da_media_time)
    u32 m_eased_at{};

    // What went to the loading screen's own presenter: each layer's description, picture and revision, by its
    // place in the screen; something changed since (a text, a logo, the screen shown again).
    struct Published
    {
        xr_string signature;
        u32 revision{};
        DaPicture pixels;
        std::shared_ptr<const xr_vector<DaPicture>> percents;
        // a texture that moves: where the static drew it and the part of it
        Fvector4 uv{};
        Irect drawn{};
    };
    xr_vector<Published> m_published;
    u32 m_revisions{};
    bool m_dirty{ true };

public:
    UILoadingScreen();
    ~UILoadingScreen() override;

    void Initialize() override;
    void InitLayout(CUIXml& uiXml);

    void Show(bool show) override;

    [[nodiscard]]
    bool IsShown() const override;

    void Update(const int stagesCompleted, const int stagesTotal) override;
    void Draw() override;

    void SetLevelLogo(const char* name) override;
    void SetLevelName(const char* name) override;
    void SetMainMenuLoading(const char* name) override;
    void SetStageTitle(const char* title) override;
    void SetStageTip(const char* header, const char* tipNumber, const char* tip) override;

    bool Publish() override;
    [[nodiscard]]
    bool NeedsPublish() const override { return m_dirty; }

    pcstr GetDebugType() override { return "UILoadingScreen"; }
};

