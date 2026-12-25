// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Static/UIShape.h"
#include "interface/ui/UICellItem.h"
#include "xrUICore/Windows/UIWindow.h"

struct ControllerAxisState;
class CActor;
class CInventoryItem;

// The wheel of weapons and devices: held open with one button, pointed with the look stick or the mouse, chosen by
// letting go. A tap takes the weapon that was in hand before this one. Every place is always the same thing, so that
// the hand learns it, and shows its item as the inventory does. The game goes on meanwhile, and the player may walk.
class CUIWeaponWheel final : public CUIWindow
{
public:
    CUIWeaponWheel();

    void Press();
    void Release();
    void Cancel();
    bool Opened() const { return m_open; }

    void Point(const ControllerAxisState& stick);
    void Point(float dx, float dy); // of the mouse
    void Step(int by); // of its wheel

    void Update() override;
    void Draw() override;
    pcstr GetDebugType() override { return "CUIWeaponWheel"; }

private:
    struct Place;
    static constexpr size_t Places = 10;
    static const Place s_places[Places];

    struct Look
    {
        float outer{ 236.f }, inner{ 128.f }, gap{ 6.f }, dead{ 0.45f }, hold{ 0.18f };
        float cell{ 41.f }; // the inventory's: its pictures are not enlarged past it
        u32 plate{}, plate_inner{}, empty{}, empty_inner{}, chosen{}, chosen_inner{}, rim{}, held{};
        float rim_width{ 2.f };
    } m_look;

    static CActor* Player();
    static CInventoryItem* ItemOf(const CActor& actor, const Place& place);
    void Open();
    void Close();
    void Select(int place);
    void Choose();
    void LastWeapon();
    void Fill();

    CUICellItem* m_cell[Places]{};
    CUIStatic* m_title{};
    CUIStatic* m_detail{};
    Fvector2 m_mouse{};
    float m_pressed_at{};
    float m_opened_at{};
    int m_selected{ -1 };
    u16 m_current_slot{};
    u16 m_previous_slot{};
    bool m_pressed{};
    bool m_open{};
};
