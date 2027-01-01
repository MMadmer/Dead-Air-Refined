// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The water on the ground (docs/dead-air/WEATHER.md, "The ground"): a grid over the level, wetted by the rain of each
// place and dried by the air, the wind and the sun that reach it. It is worked in the background from the time that has
// passed, however much of it has: after a sleep or a load the ground is as those hours have left it. Its numbers are
// configs\engine\wet_ground.ltx.
#pragma once

#include "RainField.h"

#include "xrCommon/xr_smart_pointers.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/Threading/Task.hpp"

#include <optional>

namespace env
{
class Weather;
struct OpennessFrame;
struct OpennessMap;
struct WindFrame;

// How wet the ground is at a place, each 0..1.
struct GroundWet
{
    float film{}; // the shine of wet surfaces: it comes in seconds and goes first
    float soak{}; // what the ground has taken up
    float pool{}; // what stands in its hollows
    float rain{}; // what falls there now as water

    bool operator==(const GroundWet&) const = default;
};

// Where the cells of a level are, metres.
struct GroundPlan
{
    Fvector2 corner{};
    float cell{1.f};
    int width{1}, depth{1}; // cells, z by rows

    // Over the map of a level's openness; one cell for everything without a map.
    static GroundPlan Over(const OpennessMap* map);
    size_t Count() const { return size_t(width) * size_t(depth); }
    bool operator==(const GroundPlan& other) const
    {
        return corner.x == other.corner.x && corner.y == other.corner.y && cell == other.cell && width == other.width && depth == other.depth;
    }
};

// The cells as the video card reads them: the four numbers of GroundWet, a byte each, the film in the lowest.
using GroundCells = xr_vector<u32>;

// The ground as one frame has it (EnvironmentFrame::wet).
struct GroundWetFrame
{
    GroundPlan plan;
    // Never written once they are published: a change is another object. Null while the ground is alike everywhere.
    xr_shared_ptr<const GroundCells> cells;
    GroundWet alike;
    GroundWet most; // of each number in the level
    // How far the weather wets what stands in it, 0..1: the rain's own while it falls, held while the ground dries.
    float look{};

    // The deck's cells about the eye, while the rain has gaps.
    xr_shared_ptr<const RainMap> rain_map;

    // Any thread.
    GroundWet At(const Fvector& pos) const;
    // The most of each number that is met within a square of that half side.
    GroundWet MostWithin(const Fvector& pos, float reach) const;
};

// The console's r__puddles_buildup, r__puddles_dry and r__puddles_force.
struct GroundSettings
{
    float buildup{90.f}; // the seconds a heavy rain takes to soak the ground
    float dry{4.f}; // how many times longer it takes to dry in a mild, light wind
    float force{}; // above 0: the ground is as wet as this everywhere
};
extern GroundSettings ground_settings;

// A stretch of time under one weather.
struct GroundStep
{
    float seconds{}; // of the player's clock
    RainFrame rain;
    float liquid{1.f}; // the share of what falls that is water
    float temperature{}; // C
    float wind_ms{}, wind_heading{}; // at 10 m, radians
    Fvector to_sun{0.f, -1.f, 0.f}; // a unit long, below the horizon at night
    float clear{}; // how much of the sun the clouds let through
};

// The ground of a level as a save holds it.
struct SavedGround
{
    u64 game_ms{};
    GroundPlan plan;
    Fvector2 drift{}; // of the cloud deck
    float look{};
    xr_vector<u8> cells; // the film of every cell, then the soak, then the pool; empty when everything is dry
};
// How far what stands in the weather is wet after a time under it: it follows the rain up at once and goes down as slowly
// as the ground dries; the frost takes the shine off as slowly, and otherwise it stays while the ground dries.
float look_after(float look, float target, bool falls, float temperature, float seconds, const GroundSettings& settings);

SavedGround save_ground(const GroundWetFrame& wet, const Fvector2& drift, u64 game_ms);

// The ground of a level as time works it.
class GroundGrid
{
public:
    // Dry, in the open air and sun.
    void Lay(const GroundPlan& plan);
    // As a save has it, whatever its own plan is.
    void Put(const SavedGround& saved);
    // What wind and sun reach the cells of some rows.
    void Expose(const OpennessFrame& open, const GroundStep& step, int first, int count);
    // The step's rain comes from `map` where it has gaps.
    void Pass(const GroundStep& step, const RainMap* map, const GroundSettings& settings);
    // The bytes of the cells; whether anything is left to dry.
    bool Pack(GroundCells& cells) const;

    const GroundPlan& Plan() const { return m_plan; }

private:
    struct Cell
    {
        GroundWet wet;
        float wind{1.f}, sun{1.f}; // the shares that reach it
    };
    GroundPlan m_plan;
    xr_vector<Cell> m_cells;
};

// The owner of the grid. The main thread's.
class GroundWater
{
public:
    GroundWater();
    ~GroundWater();

    // Once a frame of a level that stands. The first call begins its ground: from the saved one, or as the weather of the
    // hours before has left it.
    void Update(const RainFrame& rain, const OpennessFrame& open, const WindFrame& wind, const Weather& weather, u64 game_ms, float delta);
    // The level is left: nothing of it is read or held any more.
    void Reset();
    // A game was loaded: the ground begins anew, from the save's where it has one of this level.
    void Restore(std::optional<SavedGround>&& saved);

    const GroundWetFrame& State() const { return m_now; }
    // The ground without what the console forces on it, for a save; null until it has begun.
    const GroundWetFrame* Ground() const { return m_begun ? &m_ground : nullptr; }

private:
    struct Work;

    void Finish();
    void Take();
    void Replay(const GroundStep& now, float seconds, float target, const WindFrame& wind, const Weather& weather, bool climate);

    xr_unique_ptr<Work> m_work; // the job's own while it runs
    TaskHandle m_job{};
    bool m_busy{};

    GroundWetFrame m_ground; // as the grid has it
    GroundWetFrame m_now; // as it is told
    bool m_begun{};
    bool m_dries{}; // something is left to dry
    float m_waiting{}; // seconds that passed since the last step
    float m_interval{};
    u64 m_game_ms{};
    std::optional<SavedGround> m_saved;
};
} // namespace env
