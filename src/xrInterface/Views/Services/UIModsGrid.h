// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The mods as pictures: as many in a line as the list has room for, any number of lines under the scroll. A card is
// made only for what is in sight, one line further each way, and serves the next mod when its own is gone: pictures
// load as they come into sight and are let go with it.

#pragma once

#include "xrInterface/Model/Mods.h"

class CUICheckButton;
class CUIProgressBar;
class CUIScrollView;
class CUIStatic;
class CUIXml;

class CUIModCard final : public CUIWindow
{
public:
    CUIModCard(ui::Mods& model, CUIXml& xml, const std::function<void()>& open);
    ~CUIModCard() override;

    void Set(const ui::ModView& mod, u32 changed, bool chosen);
    // Out of sight: the picture is let go.
    void Leave();
    [[nodiscard]] const xr_string& Id() const { return m_id; }

    void SendMessage(CUIWindow* window, s16 message, void* data) override;
    bool OnMouseDown(int button) override;
    bool OnDbClick() override;
    void OnFocusReceive() override;
    void OnFocusLost() override;
    pcstr GetDebugType() override { return "CUIModCard"; }

private:
    [[nodiscard]] bool OverCheck() const;

    ui::Mods& m_model;
    const std::function<void()>& m_open;
    xr_string m_id, m_picture;
    u32 m_seen{};
    bool m_in_browser{}; // which list it was filled for

    CUIStatic* m_thumb{};
    CUIStatic* m_initial{};
    CUIStatic* m_off{};
    CUIStatic* m_name{};
    CUIStatic* m_author{};
    CUIStatic* m_tags{};
    CUIStatic* m_star{};
    CUIStatic* m_rating{};
    CUIStatic* m_sign{};
    CUICheckButton* m_check{};
    CUIProgressBar* m_load{};
    CUIStatic* m_chosen{};
    CUIStatic* m_low{};
    CUIStatic* m_focus{};
    u32 m_nameColor{};
};

class CUIModsGrid
{
public:
    explicit CUIModsGrid(ui::Mods& model) : m_model(model) {}

    // The scroll (main:list) and the card (main:row) of the layout.
    bool Init(CUIXml& xml, CUIWindow* parent);
    // Every frame while it is shown: the cards follow the scroll and the model.
    void Follow();
    void Reveal(const xr_string& id);
    // The next mod over is chosen: the arrows of the keyboard.
    void Step(int across, int down);
    void ToBegin();
    void Show(bool shown);
    // The card the gamepad begins at.
    [[nodiscard]] CUIWindow* Entry() const;

    std::function<void()> open; // the chosen one was pressed again: what its page offers first

private:
    [[nodiscard]] float Above() const; // how far it is scrolled
    void Place(size_t first, size_t last);

    ui::Mods& m_model;
    CUIXml* m_xml{};
    CUIScrollView* m_view{};
    CUIWindow* m_field{}; // as tall as all the lines, the cards lie in it
    xr_vector<CUIModCard*> m_cards; // of the field
    Fvector2 m_card{}, m_step{};
    size_t m_columns{1};
    size_t m_first{size_t(-1)}, m_last{};
    u32 m_seen{}, m_seenPage{}, m_ordered{};
};
