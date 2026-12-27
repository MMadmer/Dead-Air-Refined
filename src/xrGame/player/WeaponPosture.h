// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What people about the player see of his hands: nothing, a weapon carried, one that lies on somebody. Taken once a frame
// from the item in his hands and the crosshair's ray; whoever wants it asks here, a change is told by da_ai_on_posture.
#pragma once

#include "xrCore/xr_types.h"

#include <optional>

class CActor;

namespace posture
{
// Given to scripts: append-only.
enum class Kind : u8
{
    away,
    drawn,
    muzzle, // the muzzle rests on somebody near
    sights, // the sights do, however far he is; a grenade in the hand
    glass // binoculars at the eyes
};

enum class Tool : u8
{
    none,
    firearm,
    blade,
    grenade,
    glass
};

struct Value
{
    Kind kind{};
    Tool tool{};
    u16 target{u16(-1)}; // the living person it lies on
    float range{};

    // The range alone is no change.
    bool Same(const Value& other) const { return kind == other.kind && tool == other.tool && target == other.target; }
};

struct Sample
{
    Tool tool{};
    bool absent{}; // he has no hands to speak of: dead, in a seat, the level is still being shown for the first time
    bool shut{}; // what he does has put away the slot of his weapon: a window, a talk
    bool ready{}; // the item is up
    bool aimed{};
    bool sprint{};
    u16 target{u16(-1)}; // the living person under the crosshair
    float range{};
};

struct Limits
{
    float muzzle_m{}, blade_m{};
    u32 muzzle_ms{}, sights_ms{}; // of rest on one person
    u32 off_ms{}; // elsewhere before he is let go
    u32 hold_ms{}; // after a shut slot opens
};

class Track
{
public:
    // True: the value has changed.
    bool Update(const Sample& sample, const Limits& limits, u32 now);
    [[nodiscard]] const Value& Now() const { return m_now; }

private:
    Value m_now;
    Value m_pointing; // what the weapon lies on this moment
    u32 m_rest{}; // milliseconds it has lain there
    u32 m_off{}; // milliseconds it has been off the target of the value
    u32 m_hold{};
    u32 m_time{};

    Value Judge(const Sample& sample, const Limits& limits, u32 ms);
    Value Point(const Sample& sample, const Limits& limits, u32 ms);
    void Rest();
};
} // namespace posture

class WeaponPosture
{
public:
    // The limits of [ai_social]; without the section his hands are always empty.
    void Load();
    void Update(CActor& actor);
    [[nodiscard]] const posture::Value& Now() const { return m_track.Now(); }

private:
    std::optional<posture::Limits> m_limits;
    posture::Track m_track;
};
