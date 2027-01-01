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
#include "xrCore/Tuning.h"

namespace GamepadFeel
{
namespace
{
// configs\engine\gamepad_feel.ltx
struct GamepadKickData
{
    float of_any, of_degree;
    Fvector2 limits;

    void Read(const Tuning::Section& in)
    {
        in(of_any, "of_any");
        in(of_degree, "of_degree");
        in(limits, "limits", 0.f, 1.f);
    }
};
const Tuning::Table<GamepadKickData> g_gamepad_kick{"engine_gamepad_kick"};

struct GamepadTriggersData
{
    int aim_from, aim_strength, knife_from, knife_strength;
    Ivector2 empty;
    int empty_strength;
    Ivector2 shot;
    int burst_from;
    float strength, strength_of_kick;
    Ivector2 strength_limits;
    float burst_rate;
    Ivector2 burst_rate_limits;

    void Read(const Tuning::Section& in)
    {
        in(aim_from, "aim_from", 0, 9);
        in(aim_strength, "aim_strength", 1, 8);
        in(knife_from, "knife_from", 0, 9);
        in(knife_strength, "knife_strength", 1, 8);
        in(empty, "empty", 2, 8);
        in(empty_strength, "empty_strength", 1, 8);
        in(shot, "shot", 2, 8);
        in(burst_from, "burst_from", 0, 9);
        in(strength, "strength");
        in(strength_of_kick, "strength_of_kick");
        in(strength_limits, "strength_limits", 1, 8);
        in(burst_rate, "burst_rate");
        in(burst_rate_limits, "burst_rate_limits", 1, 255);
    }
};
const Tuning::Table<GamepadTriggersData> g_gamepad_triggers{"engine_gamepad_triggers"};

struct GamepadShotData
{
    float heavy, light, triggers, of_interval;
    Fvector2 seconds;
    float seconds_of_kick, burst_goes_on, burst_least;

    void Read(const Tuning::Section& in)
    {
        in(heavy, "heavy");
        in(light, "light");
        in(triggers, "triggers");
        in(of_interval, "of_interval");
        in(seconds, "seconds");
        in(seconds_of_kick, "seconds_of_kick");
        in(burst_goes_on, "burst_goes_on");
        in(burst_least, "burst_least");
    }
};
const Tuning::Table<GamepadShotData> g_gamepad_shot{"engine_gamepad_shot"};

struct GamepadKnifeData
{
    float heavy, heavy_of_blow, light, seconds;

    void Read(const Tuning::Section& in)
    {
        in(heavy, "heavy");
        in(heavy_of_blow, "heavy_of_blow");
        in(light, "light");
        in(seconds, "seconds");
    }
};
const Tuning::Table<GamepadKnifeData> g_gamepad_knife{"engine_gamepad_knife"};

struct GamepadExplosionData
{
    float least_radius, felt_within, least, light, seconds, seconds_of_strength;

    void Read(const Tuning::Section& in)
    {
        in(least_radius, "least_radius", EPS);
        in(felt_within, "felt_within", EPS);
        in(least, "least");
        in(light, "light");
        in(seconds, "seconds");
        in(seconds_of_strength, "seconds_of_strength");
    }
};
const Tuning::Table<GamepadExplosionData> g_gamepad_explosion{"engine_gamepad_explosion"};

struct GamepadLandingData
{
    float from, whole_over, heavy, heavy_of_fall, light_of_fall, seconds, seconds_of_fall;

    void Read(const Tuning::Section& in)
    {
        in(from, "from");
        in(whole_over, "whole_over", EPS);
        in(heavy, "heavy");
        in(heavy_of_fall, "heavy_of_fall");
        in(light_of_fall, "light_of_fall");
        in(seconds, "seconds");
        in(seconds_of_fall, "seconds_of_fall");
    }
};
const Tuning::Table<GamepadLandingData> g_gamepad_landing{"engine_gamepad_landing"};

struct GamepadLightData
{
    using Colour = std::array<u32, 3>;
    Colour rest, hurt, dying, radiation, psy;
    float seen_from, radiation_whole;
    Fvector2 radiation_glow;
    float radiation_pace;
    Fvector2 psy_glow;
    float psy_pace, heart_from;
    Fvector2 heart_pace, heart_dims;
    float every;

    void Read(const Tuning::Section& in)
    {
        in(rest, "rest", 0, 255);
        in(hurt, "hurt", 0, 255);
        in(dying, "dying", 0, 255);
        in(radiation, "radiation", 0, 255);
        in(psy, "psy", 0, 255);
        in(seen_from, "seen_from");
        in(radiation_whole, "radiation_whole");
        in(radiation_glow, "radiation_glow");
        in(radiation_pace, "radiation_pace");
        in(psy_glow, "psy_glow");
        in(psy_pace, "psy_pace");
        in(heart_from, "heart_from", EPS);
        in(heart_pace, "heart_pace");
        in(heart_dims, "heart_dims");
        in(every, "every", 0.f);
    }
};
const Tuning::Table<GamepadLightData> g_gamepad_light{"engine_gamepad_light"};

u32 color_of(const GamepadLightData::Colour& colour) { return color_rgba(colour[0], colour[1], colour[2], 255); }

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

// How hard the weapon kicks, 0..1.
float Kick(const CWeapon& weapon)
{
    const float angle = rad2deg(weapon.Stats().recoil.Dispersion);
    const GamepadKickData& kick = *g_gamepad_kick;
    return clampr(kick.of_any + angle * kick.of_degree, kick.limits.x, kick.limits.y);
}

GamepadTriggerEffect FireTrigger(const CWeapon& weapon)
{
    using Effect = GamepadTriggerEffect;
    const GamepadTriggersData& feel = *g_gamepad_triggers;
    if (smart_cast<const CWeaponKnife*>(&weapon))
        return { Effect::Resistance, u8(feel.knife_from), 0, u8(feel.knife_strength) };
    if (!weapon.GetAmmoElapsed() || weapon.IsMisfire())
        return { Effect::Weapon, u8(feel.empty.x), u8(feel.empty.y), u8(feel.empty_strength) };

    const u8 weight = u8(clampr(iFloor(feel.strength + Kick(weapon) * feel.strength_of_kick), feel.strength_limits.x,
        feel.strength_limits.y));
    const auto magazined = smart_cast<const CWeaponMagazined*>(&weapon);
    const bool automatic = magazined && magazined->GetCurrentFireMode() < 0;
    if (automatic && Device.fTimeGlobal < s_shot_until)
    {
        const float interval = weapon.Stats().interval;
        const float shots = interval > EPS ? 1.f / interval : feel.burst_rate;
        return { Effect::Vibration, u8(feel.burst_from), 0, weight,
            u8(clampr(iFloor(shots), feel.burst_rate_limits.x, feel.burst_rate_limits.y)) };
    }
    return { Effect::Weapon, u8(feel.shot.x), u8(feel.shot.y), weight };
}

u32 StateLight(CActor& actor)
{
    const GamepadLightData& look = *g_gamepad_light;
    const float health = clampr(actor.GetfHealth(), 0.f, 1.f);
    const auto& condition = actor.conditions();
    const u32 hurt = color_of(look.hurt), dying = color_of(look.dying);
    u32 color =
        health > 0.5f ? Mix(hurt, color_of(look.rest), (health - 0.5f) * 2.f) : Mix(dying, hurt, health * 2.f);

    const float radiation = clampr(condition.GetRadiation() * look.radiation_whole, 0.f, 1.f);
    if (radiation > look.seen_from && carries_dosimeter(actor))
        color = Mix(color, color_of(look.radiation), radiation *
            (look.radiation_glow.x + look.radiation_glow.y * _sin(Device.fTimeGlobal * look.radiation_pace)));
    const float psy = clampr(1.f - condition.GetPsyHealth(), 0.f, 1.f);
    if (psy > look.seen_from)
        color = Mix(color, color_of(look.psy),
            psy * (look.psy_glow.x + look.psy_glow.y * _sin(Device.fTimeGlobal * look.psy_pace)));

    // A failing heart beats in the light, faster as it fails.
    if (health < look.heart_from)
    {
        const float beat =
            _sin(Device.fTimeGlobal * std::lerp(look.heart_pace.x, look.heart_pace.y, health / look.heart_from));
        color = Mix(color, 0, look.heart_dims.x + look.heart_dims.y * beat);
    }
    return color;
}
} // namespace

void Shot(const CWeapon& weapon)
{
    if (!pInput->IsCurrentInputTypeController())
        return;
    const GamepadShotData& feel = *g_gamepad_shot;
    const float kick = Kick(weapon);
    const float length = _max(feel.seconds.x, _min(weapon.Stats().interval * feel.of_interval, feel.seconds.y)) +
        kick * feel.seconds_of_kick;
    pInput->Feedback(CInput::FeedbackController, kick * feel.heavy, kick * feel.light, length);
    const auto trigger = [&](const int axis) { return OnTrigger(kWPN_FIRE, axis) ? kick * feel.triggers : 0.f; };
    pInput->Feedback(CInput::FeedbackTriggers, trigger(XR_CONTROLLER_AXIS_TRIGGER_LEFT),
        trigger(XR_CONTROLLER_AXIS_TRIGGER_RIGHT), length);
    s_shot_until =
        Device.fTimeGlobal + _max(weapon.Stats().interval * feel.burst_goes_on, feel.burst_least);
}

void KnifeBlow(float strength)
{
    const GamepadKnifeData& feel = *g_gamepad_knife;
    if (pInput->IsCurrentInputTypeController())
        pInput->Feedback(
            CInput::FeedbackController, feel.heavy + strength * feel.heavy_of_blow, feel.light, feel.seconds);
}

void Explosion(const Fvector& position, float radius)
{
    if (!pInput->IsCurrentInputTypeController())
        return;
    const GamepadExplosionData& feel = *g_gamepad_explosion;
    const float reach = _max(radius, feel.least_radius) * feel.felt_within;
    const float strength = 1.f - Device.vCameraPosition.distance_to(position) / reach;
    if (strength > feel.least)
        pInput->Feedback(CInput::FeedbackController, strength, strength * strength * feel.light,
            feel.seconds + strength * feel.seconds_of_strength);
}

void Landing(float speed)
{
    if (!pInput->IsCurrentInputTypeController())
        return;
    const GamepadLandingData& feel = *g_gamepad_landing;
    const float strength = clampr((speed - feel.from) / feel.whole_over, 0.f, 1.f);
    pInput->Feedback(CInput::FeedbackController, feel.heavy + strength * feel.heavy_of_fall,
        strength * feel.light_of_fall, feel.seconds + strength * feel.seconds_of_fall);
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
            aim = { GamepadTriggerEffect::Resistance, u8(g_gamepad_triggers->aim_from), 0,
                u8(g_gamepad_triggers->aim_strength) };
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
    next_light = Device.ContinualSeconds() + g_gamepad_light->every;
    pInput->SetGamepadLight(Device.fTimeGlobal < s_held_until ? s_held_light : StateLight(actor));
}

void Rest()
{
    pInput->SetTriggerEffects({}, {});
    pInput->SetGamepadLight(color_of(g_gamepad_light->rest));
}

void HoldLight(u32 color, float seconds)
{
    s_held_light = color;
    s_held_until = Device.fTimeGlobal + seconds;
}
} // namespace GamepadFeel
