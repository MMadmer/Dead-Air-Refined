// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/PdaPages.h"
#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Pda/UIRows.h"

// A companion of the player: his face, health, how far he is.
class CUICompanionCard final : public CUIRow
{
public:
    CUICompanionCard() : CUIRow("CUICompanionCard") {}

    void Init(CUIXml& xml, pcstr path);
    // The card takes any width: what stands at the right of the face grows with it.
    void Stretch(float width);
    using CUIWindow::Show;
    // `star`: the colour of his squad.
    void Show(const ui::CompanionView& companion, u32 star);
    pcstr GetDebugType() override { return "CUICompanionCard"; }

private:
    SPersonParts m_person;
    CUIShape* m_leader{};
    CUIStatic* m_place{}; // the metres, or the level when he is on another one
    CUIShape* m_heart{};
    CUIShape* m_health{};
};

// All that is known of a companion: a sheet over his card.
class CUICompanionSheet final : public CUIWindow
{
public:
    CUICompanionSheet() : CUIWindow("CUICompanionSheet") {}

    void Init(CUIXml& xml, pcstr path);
    void Tell(const ui::CompanionView& companion, const CUIWindow& card);
    pcstr GetDebugType() override { return "CUICompanionSheet"; }

private:
    SPersonParts m_person;
    CUIStatic* m_level{};
    CUIStatic* m_move{};
    CUIStatic* m_combat{};
    CUIStatic* m_distance{};
    CUIShape* m_stealth{};
    CUIShape* m_may_go{};
    CUIShape* m_may_travel{};
    CUIStatic* m_stalkers{};
    CUIStatic* m_mutants{};
    CUIStatic* m_artefacts{};
};

// The orders to a companion or to all of them: a row each, changed in place and sent at once.
class CUIOrdersSheet final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIOrdersSheet() : CUIWindow("CUIOrdersSheet") {}

    void Init(CUIXml& xml, pcstr path);
    // The page keeps everything under the sheet still while it is shown.
    void Open(u16 who, const CUIWindow& owner);
    // The orders as they are now.
    void Refill();
    [[nodiscard]] u16 Who() const { return m_who; }

    void Show(bool status) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    pcstr GetDebugType() override { return "CUIOrdersSheet"; }

private:
    class Row final : public CUIRow
    {
    public:
        Row() : CUIRow("CUIOrderRow") {}
        void Update() override;

        CUIStatic* value{};
        CUIShape* check{};
        CUIShape* mark{};
        CUIShape* less{};
        CUIShape* more{};
    };

    [[nodiscard]] u8 ValueOf(ui::Order order) const;
    // To the next value of the row, or to the one before it.
    void Turn(size_t row, int way);
    [[nodiscard]] int Hovered() const;

    std::array<Row*, ui::OrderKinds> m_rows{};
    u16 m_who{ui::Relations::All};
};
