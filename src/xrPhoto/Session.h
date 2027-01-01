// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The photo mode while it is open (docs/dead-air/PHOTO_MODE.md): the camera in flight, what the panel turns, the shot. The
// world stands still until it is told to go.
#pragma once

#include "xrPhoto/Rows.h"
#include "xrPhoto/World.h"

#include <array>

namespace photo
{
class Session
{
public:
    static constexpr u32 LampCount = 3;

    explicit Session(World& world);
    ~Session();

    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Once a frame; false: there is nothing to photograph any more.
    bool Frame(const Hands& hands, float seconds);

    // ---- the panel
    [[nodiscard]] float ValueOf(Row row) const;
    // Of the scale, 0 to 1.
    [[nodiscard]] float ShareOf(Row row) const;
    // An id of a string, a text that is the same in every language, or a number with the id of the string it stands in.
    struct Words
    {
        xr_string text;
        pcstr unit{};
        bool operator==(const Words&) const = default;
    };
    [[nodiscard]] Words WordsOf(Row row) const;
    // Whether it changes anything as the rest stands.
    [[nodiscard]] bool Serves(Row row) const;

    void Step(Row row, int by);
    void SetShare(Row row, float share);
    void Act(Row row);
    void Reset();

    // ---- the keys that work with the panel hidden
    // The world goes or stands still.
    void RunOrStop();
    // One pace faster or slower: a world that stands still goes at the slowest.
    void Hasten(int by);
    // The paces of a world that goes, round and round.
    void NextPace();
    void Zoom(int steps) { Step(Row::Lens, steps); }
    // What lies at the point of the picture becomes sharp.
    void FocusAt(const Fvector2& point);
    void Shoot();

    // ---- what the window shows
    [[nodiscard]] bool Shooting() const { return m_shot != 0; }
    [[nodiscard]] u32 Shots() const { return m_shots; }
    [[nodiscard]] float Pace() const { return ValueOf(Row::Pace); }
    [[nodiscard]] const Eye& Camera() const { return m_eye; }

private:
    struct Light
    {
        std::array<float, size_t(Row::LampShadow) - size_t(Row::LampOn) + 1> values;
        Eye from;
        bool placed{};
    };

    // The window is off the picture so many frames before it is taken: what is gathered over frames has gathered.
    static constexpr u32 frames_before_shot = 5, frames_after_shot = 2;

    float& value(Row row);
    [[nodiscard]] u32 choices(Row row) const;
    void set(Row row, float value);
    // Gives the world or the picture what has changed.
    void apply(Row row);
    void apply_look() const;
    void apply_lamp(u32 lamp);
    void apply_stand();
    void usual_values();

    World& m_world;
    const Eye m_start;
    Eye m_eye;
    Flight m_flight;
    std::array<float, size_t(Row::Count)> m_values{};
    std::array<Light, LampCount> m_lamps;
    std::optional<Fvector> m_player_at;
    float m_last_pace{1.f};
    float m_moment{}; // left of the moment the world goes on for
    float m_hour; // it was when the mode was opened
    u32 m_shot{}; // the frame of it, from 1
    u32 m_shots{};
};
} // namespace photo
