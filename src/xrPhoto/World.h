// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the photo mode asks of the game. The game answers it (xrGame/interface/PhotoWorld.cpp) and puts everything back when it goes.
#pragma once

#include "xrPhoto/Eye.h"

#include <optional>
#include <span>

namespace photo
{
// Somebody the picture may do without.
enum class Cast : u8
{
    Player,
    Weapon, // in the hands of the player
    People,
    Monsters,
    Count
};

// How the player stands for the picture.
struct Stand
{
    u32 pose{}; // among World::Poses
    float moment{}; // of its motion, 0 to 1
    float turn{}; // radians, over how he stood
    std::optional<Fvector> place; // his feet; none: where he was

    bool operator==(const Stand& other) const
    {
        return pose == other.pose && moment == other.moment && turn == other.turn && place.has_value() == other.place.has_value() &&
            (!place || place->similar(*other.place));
    }
};

struct Lamp
{
    Fvector place{};
    float heading{}, pitch{};
    Fvector colour{}; // with its brightness
    float range{}; // metres
    float angle{}; // radians; a full turn: to every side
    bool shadow{};
};

class World
{
public:
    virtual ~World() = default;

    // The level is there and the player is alive.
    [[nodiscard]] virtual bool Holds() const = 0;
    // The eye of the player.
    [[nodiscard]] virtual Eye Start() const = 0;
    // The width of the screen to its height.
    [[nodiscard]] virtual float Wide() const = 0;
    // How far from the eye of the player the camera flies, metres.
    [[nodiscard]] virtual float Reach() const = 0;

    // Where the camera comes to that wants to go this way.
    virtual Fvector Go(const Eye& eye, const Fvector& way, bool through_walls) = 0;
    virtual void Show(const Eye& eye) = 0;
    // What is seen first along the ray; none: the sky.
    [[nodiscard]] virtual std::optional<Fvector> Meet(const Fvector& from, const Fvector& ray) const = 0;

    // The ids of their names; the first of each is what the game has by itself.
    [[nodiscard]] virtual std::span<const shared_str> Weathers() const = 0;
    [[nodiscard]] virtual std::span<const shared_str> Poses() const = 0;

    // The time of the day, hours.
    [[nodiscard]] virtual float Hour() const = 0;
    virtual void SetHour(float hour) = 0;
    virtual void SetWeather(u32 weather) = 0;
    // How fast the time goes: 0, and the world stands still; 1, and it goes as in the game.
    virtual void SetPace(float pace) = 0;

    virtual void SetShown(Cast who, bool shown) = 0;
    // His pose is seen by the eye of the player alone: a body the camera looks at from behind is the game's own.
    [[nodiscard]] virtual bool CanPose() const = 0;
    virtual void SetStand(const Stand& stand) = 0;
    virtual void SetLamp(u32 lamp, const Lamp* light) = 0;

    // The last frame that was drawn becomes a file.
    virtual void Shoot() = 0;
};
} // namespace photo
