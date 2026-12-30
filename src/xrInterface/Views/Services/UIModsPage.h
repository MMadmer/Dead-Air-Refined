// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The page of the chosen mod: what it is, what can be done with it, where it leads, what it says and what is said of
// it.

#pragma once

#include "xrInterface/Model/Mods.h"
#include "xrInterface/Views/Services/ServiceParts.h"

class CUIModsPage final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    enum class Press : u8
    {
        Primary,
        Stop,
        Toggle,
        Remove,
        Report,
        Check,
        Review,
        Count,
    };

    explicit CUIModsPage(ui::Mods& model) : CUIWindow("CUIModsPage"), m_model(model) {}

    bool Init(CUIXml& xml);
    void Bind(ui::Binder& binder);
    // Every frame, after the binder: what was changed by several fields is laid once.
    void Follow();
    std::function<void(Press)> press;

    // What the gamepad begins at when it comes here.
    [[nodiscard]] CUIWindow* Entry() const;
    // Of the page as it stands; none: it has no such button.
    [[nodiscard]] CUIWindow* Button(Press what) const;
    // What the main button says, for the console too.
    [[nodiscard]] static pcstr Words(ui::ModAct act);

    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool ScrollAt(const Fvector2& at, float by) override;
    pcstr GetDebugType() override { return "CUIModsPage"; }

private:
    void ShowPage(const ui::ModPage& page);
    void Lay();
    void ShowBody();
    void AddReview(const ui::ReviewView& review);

    ui::Mods& m_model;
    CUIXml* m_xml{};

    CUIStatic* m_thumb{};
    CUIStatic* m_initial{};
    CUIStatic* m_name{};
    CUIStatic* m_author{};
    CUIStatic* m_version{};
    CUIStatic* m_newsSign{};
    CUIStatic* m_news{};
    CUIStatic* m_status{};
    CUIStatic* m_verdict{};
    CUIStatic* m_mode{};
    CUIStatic* m_tags{};
    CUIStatic* m_network{};
    ServiceParts::Stars m_stars;
    CUIStatic* m_rating{};
    CUIStatic* m_votes{};
    CUIButton* m_buttons[size_t(Press::Count)]{};
    CUIProgressBar* m_load{};
    CUIStatic* m_shield{};
    CUIButton* m_links[ui::ModPage::Links]{};
    CUIWindow* m_rule{};
    CUIScrollView* m_body{};

    // Of the layout: between lines, between blocks and round the links.
    float m_gap{}, m_block{}, m_linkGap{};
    float m_left{}, m_width{}; // of the row of buttons
    float m_pictureBottom{}, m_top{};
    xr_string m_shown, m_picture;
    bool m_layDirty{}, m_bodyDirty{};
};
