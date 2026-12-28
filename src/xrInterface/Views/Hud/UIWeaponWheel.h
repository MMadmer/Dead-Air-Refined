// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Model/Wheel.h"
#include "xrUICore/Windows/UIWindow.h"

struct ControllerAxisState;
struct SUIShapeSkin;
class CUICellItem;
class CUIShape;
class CUIStatic;

// The wheel of weapons and devices: held open with one button, pointed with the look stick or the mouse, chosen by
// letting go. A tap takes the weapon that was in hand before this one. The game goes on meanwhile, slowed and blurred by
// whoever owns the wheel, and the player may walk.
class CUIWeaponWheel final : public CUIWindow
{
public:
    explicit CUIWeaponWheel(ui::Wheel& model);

    void Press();
    void Release();
    void Cancel();
    bool Opened() const { return GetVisible(); }
    // How far it has come out, 0 to 1, also on its way back; the pace the game keeps when it is out whole.
    float Share() const { return m_share; }
    float Slowest() const { return m_slowest; }

    void Point(const ControllerAxisState& stick);
    void Point(float dx, float dy); // of the mouse
    void Step(int by); // of its wheel

    // Shows it at once, with no button held: over what its model holds.
    void Open();

    void Update() override;
    pcstr GetDebugType() override { return "CUIWeaponWheel"; }

private:
    static constexpr size_t Places = size_t(ui::WheelSlot::Count);
    static constexpr int Rounds = 100; // ticks at the most

    void Close();
    void Select(int place);
    void ShowPlaces();
    void ShowHub();
    void ShowRounds(const ui::WheelPlace& place);
    void ShowStock(int count);

    CUIShape* Look(pcstr style, float radius);
    void Around(CUIWindow& window, float radius, float angle, const Fvector2& size) const;
    const ui::WheelPlace* At(int place) const;

    ui::Wheel& m_model;
    ui::Binder m_binder;

    // units of 768 lines
    float m_outer{290.f}, m_inner{152.f}, m_cell_side{41.f};
    float m_dead{0.45f}, m_hold{0.18f};
    float m_slowest{0.25f};
    float m_share{};
    float m_ring{}, m_spoke{};

    CUICellItem* m_cell[Places]{};
    CUIShape* m_empty[Places]{};
    CUIShape* m_chosen{};
    CUIShape* m_frame{};
    CUIShape* m_held{};
    CUIShape* m_hand{};
    CUIShape* m_rounds{};
    xr_vector<CUIShape*> m_stock;
    CUIStatic* m_title{};
    CUIStatic* m_title_long{};
    CUIStatic* m_detail{};
    Frect m_rounds_room{};

    Fvector2 m_mouse{};
    float m_pressed_at{};
    float m_moved_at{};
    int m_selected{-1};
    bool m_pressed{};
};
