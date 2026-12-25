// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The frame as a table (docs/dead-air/ENGINE_ARCHITECTURE.md, 3): what runs in it, in which phase, over which data. The
// engine's part of the table is FrameSystems.cpp, the game's is xrGame/run/frame_systems.cpp.
#pragma once

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include <span>

namespace xray::frame
{
// In order. All of them run on the primary thread but Beside: a line of its own, on one worker, while Render draws.
enum class Phase : u8
{
    Input,
    Time,
    Schedule,
    PrePhysics,
    Physics,
    PostPhysics,
    Objects,
    Camera,
    Interface,
    Pose,
    Render,
    Beside,
    End,
    Count
};

[[nodiscard]] pcstr phase_name(Phase phase);

// What a system reads and writes, by the whole.
enum Data : u32
{
    Clock = 1 << 0, // the frame's number and times, the season's day
    Devices = 1 << 1, // the keyboard, the mouse, the gamepad
    Weather = 1 << 2, // the environment of the frame, its wind, snow and ice
    Scripts = 1 << 3, // the state of Lua
    Offline = 1 << 4, // the server's objects: the offline life and the network
    Objects = 1 << 5, // the level's objects
    Carried = 1 << 6, // the state and the place of what the creatures hold
    Poses = 1 << 7, // the bones of the skeletons
    Minds = 1 << 8, // memory, goals and paths of the creatures
    Bodies = 1 << 9, // the physics world
    Bullets = 1 << 10, // what flies
    Tracers = 1 << 11, // what the picture shows of it
    Map = 1 << 12, // the marks of the map
    Sounds = 1 << 13, // the emitters and the listener
    Windows = 1 << 14, // the interface
    View = 1 << 15, // the camera
    Picture = 1 << 16, // the renderer, its scene and particles
};

struct System
{
    pcstr name;
    Phase phase;
    void (*run)();
    u32 reads{};
    u32 writes{};
    // A system of the same phase this one follows wherever the tables put it.
    pcstr after{};
};

// Two systems, one of Render and one of Beside, that share data on purpose, and what keeps it whole.
struct Overlap
{
    pcstr drawn, beside;
    u32 data;
    pcstr why;
};

struct Table
{
    std::span<const System> systems;
    std::span<const Overlap> overlaps{};
};

class Schedule
{
public:
    struct Entry
    {
        System system;
        float ms{}; // smoothed
    };

    // Within a phase the systems go in the order of the tables. Answers why the tables are no schedule, or nothing.
    [[nodiscard]] xr_string build(std::span<const Table> tables);

    void run(Phase first, Phase last);
    void run(Phase phase) { run(phase, phase); }

    [[nodiscard]] std::span<const Entry> entries() const { return m_entries; }

private:
    xr_vector<Entry> m_entries;
    std::array<size_t, size_t(Phase::Count) + 1> m_first{};

    [[nodiscard]] std::span<const Entry> of(Phase phase) const;
    [[nodiscard]] xr_string clash(std::span<const Table> tables) const;
};
} // namespace xray::frame
