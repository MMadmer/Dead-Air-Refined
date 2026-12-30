// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "item/da_gamepad_feedback.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "player/hazard_sense.h"
#include "item/Inventory.h"
#include "item/WeaponMagazined.h"
#include "item/WeaponKnife.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "base/combat/CameraRecoil.h"
#include "base/combat/WeaponStats.h"
#include "object/Entity.h"
#include "object/EntityCondition.h"
#include "item/HudItem.h"
#include "item/InventoryOwner.h"
#include "object/ShootingObject.h"
#include "item/Weapon.h"

namespace GamepadFeel
{
namespace
{
constexpr u32 RestingLight = color_rgba(120, 116, 108, 255); // ash

u32 s_held_light{};
float s_held_until{};
float s_shot_until{};

bool OnTrigger(EGameActions action, int axis) { return GetActionDik(action, 2) == axis; }

u32 Mix(u32 a, u32 b, float share)
{
    return color_rgba(u32(std::lerp(float(color_get_R(a)), float(color_get_R(b)), share)),
        u32(std::lerp(float(color_get_G(a)), float(color_get_G(b)), share)),
        u32(std::lerp(float(color_get_B(a)), float(color_get_B(b)), share)), 255);
}

// How hard the weapon kicks, 0..1: a pistol about a third, a battle rifle or a shotgun near one.
float Kick(const CWeapon& weapon)
{
    const float angle = rad2deg(weapon.Stats().recoil.Dispersion);
    return clampr(0.2f + angle * 0.25f, 0.25f, 1.f);
}

GamepadTriggerEffect FireTrigger(const CWeapon& weapon)
{
    using Effect = GamepadTriggerEffect;
    if (smart_cast<const CWeaponKnife*>(&weapon))
        return { Effect::Resistance, 2, 0, 2 };
    if (!weapon.GetAmmoElapsed() || weapon.IsMisfire())
        return { Effect::Weapon, 2, 4, 1 }; // a dry click

    const u8 weight = u8(clampr(iFloor(2.f + Kick(weapon) * 5.f), 2, 7));
    const auto magazined = smart_cast<const CWeaponMagazined*>(&weapon);
    const bool automatic = magazined && const_cast<CWeaponMagazined*>(magazined)->GetCurrentFireMode() < 0;
    if (automatic && Device.fTimeGlobal < s_shot_until)
    {
        const float interval = weapon.Stats().interval;
        const float shots = interval > EPS ? 1.f / interval : 10.f;
        return { Effect::Vibration, 3, 0, weight, u8(clampr(iFloor(shots), 4, 30)) };
    }
    return { Effect::Weapon, 2, 5, weight };
}

u32 StateLight(CActor& actor)
{
    const float health = clampr(actor.GetfHealth(), 0.f, 1.f);
    const auto& condition = actor.conditions();
    const u32 hurt = color_rgba(200, 110, 20, 255), dying = color_rgba(200, 10, 0, 255);
    u32 color = health > 0.5f ? Mix(hurt, RestingLight, (health - 0.5f) * 2.f) : Mix(dying, hurt, health * 2.f);

    const float radiation = clampr(condition.GetRadiation() * 2.f, 0.f, 1.f);
    if (radiation > 0.05f && carries_dosimeter(actor))
        color = Mix(color, color_rgba(70, 150, 10, 255), radiation * (0.5f + 0.3f * _sin(Device.fTimeGlobal * 3.f)));
    const float psy = clampr(1.f - condition.GetPsyHealth(), 0.f, 1.f);
    if (psy > 0.05f)
        color = Mix(color, color_rgba(60, 40, 190, 255), psy * (0.6f + 0.4f * _sin(Device.fTimeGlobal * 5.f)));

    // A failing heart beats in the light, faster as it fails.
    if (health < 0.3f)
    {
        const float beat = _sin(Device.fTimeGlobal * std::lerp(9.f, 4.f, health / 0.3f));
        color = Mix(color, 0, 0.35f + 0.35f * beat);
    }
    return color;
}
} // namespace

void Shot(const CWeapon& weapon)
{
    if (!pInput->IsCurrentInputTypeController())
        return;
    const float kick = Kick(weapon);
    const float length = _max(0.07f, _min(weapon.Stats().interval * 0.7f, 0.16f)) + kick * 0.05f;
    pInput->Feedback(CInput::FeedbackController, kick * 0.8f, kick * 0.45f, length);
    pInput->Feedback(CInput::FeedbackTriggers, OnTrigger(kWPN_FIRE, XR_CONTROLLER_AXIS_TRIGGER_LEFT) ? kick * 0.6f : 0.f,
        OnTrigger(kWPN_FIRE, XR_CONTROLLER_AXIS_TRIGGER_RIGHT) ? kick * 0.6f : 0.f, length);
    s_shot_until = Device.fTimeGlobal + _max(weapon.Stats().interval * 1.5f, 0.12f);
}

void KnifeBlow(float strength)
{
    if (pInput->IsCurrentInputTypeController())
        pInput->Feedback(CInput::FeedbackController, 0.1f + strength * 0.25f, 0.15f, 0.09f);
}

void Explosion(const Fvector& position, float radius)
{
    if (!pInput->IsCurrentInputTypeController())
        return;
    const float reach = _max(radius, 1.f) * 5.f;
    const float strength = 1.f - Device.vCameraPosition.distance_to(position) / reach;
    if (strength > 0.05f)
        pInput->Feedback(CInput::FeedbackController, strength, strength * strength * 0.6f, 0.15f + strength * 0.45f);
}

void Landing(float speed)
{
    if (!pInput->IsCurrentInputTypeController())
        return;
    const float strength = clampr((speed - 4.f) / 10.f, 0.f, 1.f);
    pInput->Feedback(CInput::FeedbackController, 0.15f + strength * 0.75f, strength * 0.4f, 0.08f + strength * 0.15f);
}

void Update(CActor& actor)
{
    if (!pInput->IsCurrentInputTypeController())
        return;

    GamepadTriggerEffect fire, aim;
    const auto weapon = smart_cast<CWeapon*>(actor.inventory().ActiveItem());
    if (weapon && actor.g_Alive() && !actor.inventory_disabled() && !weapon->IsHiding() && !weapon->IsHidden())
    {
        fire = FireTrigger(*weapon);
        if (weapon->IsZoomEnabled())
            aim = { GamepadTriggerEffect::Resistance, 3, 0, 2 };
    }
    const auto on = [&](int axis)
    {
        return OnTrigger(kWPN_FIRE, axis) ? fire : OnTrigger(kWPN_ZOOM, axis) ? aim : GamepadTriggerEffect{};
    };
    pInput->SetTriggerEffects(on(XR_CONTROLLER_AXIS_TRIGGER_LEFT), on(XR_CONTROLLER_AXIS_TRIGGER_RIGHT));

    // Every change of the colour is a report to the gamepad, and over Bluetooth the queue for them is short.
    static float next_light = 0.f;
    if (Device.ContinualSeconds() < next_light && next_light - Device.ContinualSeconds() < 1.f)
        return;
    next_light = Device.ContinualSeconds() + 0.05f;
    pInput->SetGamepadLight(Device.fTimeGlobal < s_held_until ? s_held_light : StateLight(actor));
}

void Rest()
{
    pInput->SetTriggerEffects({}, {});
    pInput->SetGamepadLight(RestingLight);
}

void HoldLight(u32 color, float seconds)
{
    s_held_light = color;
    s_held_until = Device.fTimeGlobal + seconds;
}
} // namespace GamepadFeel
