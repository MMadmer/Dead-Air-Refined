// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/GroundWater.h"

#include "da_climate.h"
#include "da_season.h"
#include "da_snow_field.h"
#include "env/Openness.h"
#include "env/SunLight.h"
#include "env/Weather.h"
#include "env/Wind.h"

#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <atomic>

namespace env
{
GroundSettings ground_settings;

namespace
{
struct WetGround
{
    float game_rate, least_rain, step_every, still_every, look_unknown, dry_under;
    int exposed_part;
    void Read(const Tuning::Section& in)
    {
        in(game_rate, "game_rate", 0.001f);
        in(least_rain, "least_rain", 0.f);
        in(step_every, "step_every", 0.f);
        in(still_every, "still_every", 0.f);
        in(exposed_part, "exposed_part", 1, 4096);
        in(look_unknown, "look_unknown", 0.f, 1.f);
        in(dry_under, "dry_under");
    }
};
const Tuning::Table<WetGround> g_wet_ground{"engine_wet_ground"};

struct WetGroundPast
{
    float from, by_step, step, unknown;
    void Read(const Tuning::Section& in)
    {
        in(from, "from", 0.001f);
        in(by_step, "by_step", 1.f, 86400.f);
        in(step, "step", 1.f);
        in(unknown, "unknown", 0.f);
    }
};
const Tuning::Table<WetGroundPast> g_wet_ground_past{"engine_wet_ground_past"};

// (A save takes no more than 256 cells a side, of 1 to 64 m.)
struct WetGroundCells
{
    float across;
    Fvector2 size;
    int most;
    void Read(const Tuning::Section& in)
    {
        in(across, "across", 1.f);
        in(size, "size", 1.f, 64.f);
        in(most, "most", 1, 256);
    }
};
const Tuning::Table<WetGroundCells> g_wet_ground_cells{"engine_wet_ground_cells"};

struct WetGroundWets
{
    float least, by_rain, film, pool;
    void Read(const Tuning::Section& in)
    {
        in(least, "least");
        in(by_rain, "by_rain");
        in(film, "film");
        in(pool, "pool");
    }
};
const Tuning::Table<WetGroundWets> g_wet_ground_wets{"engine_wet_ground_wets"};

struct WetGroundDries
{
    float mild, doubles_by, still, by_wind, wind_most, film, pool, look;
    Fvector2 warmth;
    void Read(const Tuning::Section& in)
    {
        in(mild, "mild");
        in(doubles_by, "doubles_by", 0.001f);
        in(warmth, "warmth", 0.f, 1000.f);
        in(still, "still");
        in(by_wind, "by_wind");
        in(wind_most, "wind_most");
        in(film, "film");
        in(pool, "pool");
        in(look, "look", 0.001f);
    }
};
const Tuning::Table<WetGroundDries> g_wet_ground_dries{"engine_wet_ground_dries"};

constexpr float day_seconds = 86400.f;

float unpack(u32 word, u32 shift) { return float((word >> shift) & 255u) * (1.f / 255.f); }
u32 pack(float value) { return u32(clampr(value, 0.f, 1.f) * 255.f + 0.5f); }

GroundWet unpack(u32 word) { return {unpack(word, 0), unpack(word, 8), unpack(word, 16), unpack(word, 24)}; }
u32 pack(const GroundWet& wet) { return pack(wet.film) | pack(wet.soak) << 8 | pack(wet.pool) << 16 | pack(wet.rain) << 24; }

GroundWet mix(const GroundWet& a, const GroundWet& b, float f)
{
    return {a.film + (b.film - a.film) * f, a.soak + (b.soak - a.soak) * f, a.pool + (b.pool - a.pool) * f, a.rain + (b.rain - a.rain) * f};
}

// The cells about a place and how far it is from the first of them to the last, the edge going on for ever.
struct Between
{
    int left, right, top, bottom;
    float across, down;

    Between(const GroundPlan& plan, float x, float z)
    {
        // (What is no number at all - a script's - is the first cell.)
        const auto held = [](float at, int cells) { return at > 0.f ? std::min(at, float(cells - 1)) : 0.f; };
        const float column = held((x - plan.corner.x) / plan.cell - 0.5f, plan.width);
        const float row = held((z - plan.corner.y) / plan.cell - 0.5f, plan.depth);
        left = int(column);
        top = int(row);
        right = std::min(left + 1, plan.width - 1);
        bottom = std::min(top + 1, plan.depth - 1);
        across = column - float(left);
        down = row - float(top);
    }
};

GroundWet most_of(const GroundWet& a, const GroundWet& b)
{
    return {std::max(a.film, b.film), std::max(a.soak, b.soak), std::max(a.pool, b.pool), std::max(a.rain, b.rain)};
}

// The seconds of a day some seconds of the game ago.
float clock_before(float clock, float ago)
{
    const float then = std::fmod(clock - ago, day_seconds);
    return then < 0.f ? then + day_seconds : then;
}

Fvector way_to(const SDaSun& sun)
{
    const float flat = _cos(sun.elevation);
    return {_sin(sun.azimuth) * flat, _sin(sun.elevation), -_cos(sun.azimuth) * flat};
}

// Where the sun stood some seconds of the game ago: below the horizon at night, whatever lights the level then.
Fvector way_to_sun(const Weather& weather, float ago)
{
    const float azimuth = weather.now.sun_azimuth;
    if (da_season_daylight())
        return way_to(da_sun_at(clock_before(weather.LevelClock(), ago), da_season_day(), azimuth));
    return way_to(stock_sun(clock_before(weather.Clock(), ago), azimuth));
}

// A buffer nobody reads any more, or a new one.
template <typename T>
xr_shared_ptr<T> spare(xr_vector<xr_shared_ptr<T>>& buffers)
{
    for (const xr_shared_ptr<T>& buffer : buffers)
        if (buffer.use_count() == 1)
        {
            // (The last of its readers has let it go on another thread.)
            std::atomic_thread_fence(std::memory_order_acquire);
            return buffer;
        }
    return buffers.emplace_back(xr_make_shared<T>());
}
} // namespace

// ---- What is told of it ---------------------------------------------------------------------

GroundPlan GroundPlan::Over(const OpennessMap* map)
{
    GroundPlan plan;
    if (!map)
        return plan;
    const float side_x = float(map->width) * map->texel, side_z = float(map->depth) * map->texel;
    const float most = std::max(side_x, side_z);
    const WetGroundCells& law = *g_wet_ground_cells;
    plan.corner = map->corner;
    plan.cell = std::max(clampr(most / law.across, law.size.x, law.size.y), most / float(law.most));
    plan.width = clampr(iCeil(side_x / plan.cell), 1, law.most);
    plan.depth = clampr(iCeil(side_z / plan.cell), 1, law.most);
    return plan;
}

GroundWet GroundWetFrame::At(const Fvector& pos) const
{
    if (!cells)
        return alike;
    const Between at(plan, pos.x, pos.z);
    const u32* first = cells->data() + size_t(at.top) * size_t(plan.width);
    const u32* second = cells->data() + size_t(at.bottom) * size_t(plan.width);
    return mix(mix(unpack(first[at.left]), unpack(first[at.right]), at.across),
        mix(unpack(second[at.left]), unpack(second[at.right]), at.across), at.down);
}

GroundWet GroundWetFrame::MostWithin(const Fvector& pos, float reach) const
{
    if (!cells)
        return alike;
    const Between from(plan, pos.x - reach, pos.z - reach), to(plan, pos.x + reach, pos.z + reach);
    GroundWet found;
    for (int row = from.top; row <= to.bottom; ++row)
        for (int column = from.left; column <= to.right; ++column)
            found = most_of(found, unpack((*cells)[size_t(row) * size_t(plan.width) + size_t(column)]));
    return found;
}

SavedGround save_ground(const GroundWetFrame& wet, const Fvector2& drift, u64 game_ms)
{
    SavedGround saved;
    saved.game_ms = game_ms;
    saved.plan = wet.plan;
    saved.drift = drift;
    saved.look = wet.look;
    if (std::max({wet.most.film, wet.most.soak, wet.most.pool}) <= 0.f)
        return saved;
    const size_t count = wet.plan.Count();
    saved.cells.resize(count * 3);
    const u32 everywhere = pack(wet.alike);
    for (size_t i = 0; i < count; ++i)
    {
        const u32 word = wet.cells ? (*wet.cells)[i] : everywhere;
        for (u32 plane = 0; plane < 3; ++plane)
            saved.cells[plane * count + i] = u8(word >> (plane * 8));
    }
    return saved;
}

// ---- The grid -------------------------------------------------------------------------------

void GroundGrid::Lay(const GroundPlan& plan)
{
    m_plan = plan;
    m_cells.assign(plan.Count(), {});
}

void GroundGrid::Put(const SavedGround& saved)
{
    const size_t count = saved.plan.Count();
    if (saved.cells.size() != count * 3)
        return;
    const auto wet_of = [&](int column, int row)
    {
        const u8* cell = &saved.cells[size_t(row) * size_t(saved.plan.width) + size_t(column)];
        return GroundWet{float(cell[0]) * (1.f / 255.f), float(cell[count]) * (1.f / 255.f), float(cell[2 * count]) * (1.f / 255.f), 0.f};
    };
    for (int row = 0; row < m_plan.depth; ++row)
        for (int column = 0; column < m_plan.width; ++column)
        {
            const Between at(saved.plan, m_plan.corner.x + (float(column) + 0.5f) * m_plan.cell, m_plan.corner.y + (float(row) + 0.5f) * m_plan.cell);
            m_cells[size_t(row) * size_t(m_plan.width) + size_t(column)].wet = mix(mix(wet_of(at.left, at.top), wet_of(at.right, at.top), at.across),
                mix(wet_of(at.left, at.bottom), wet_of(at.right, at.bottom), at.across), at.down);
        }
}

void GroundGrid::Expose(const OpennessFrame& open, const GroundStep& step, int first, int count)
{
    if (!open.map)
        return;
    for (int row = first; row < first + count; ++row)
        for (int column = 0; column < m_plan.width; ++column)
        {
            Cell& cell = m_cells[size_t(row) * size_t(m_plan.width) + size_t(column)];
            const Fvector ground = open.OpenGround(
                m_plan.corner.x + (float(column) + 0.5f) * m_plan.cell, m_plan.corner.y + (float(row) + 0.5f) * m_plan.cell, m_plan.cell);
            cell.wind = open.Wind(ground, step.wind_heading, 1.f);
            cell.sun = open.Sun(ground, step.to_sun);
        }
}

void GroundGrid::Pass(const GroundStep& step, const RainMap* map, const GroundSettings& settings)
{
    const WetGroundWets wet_by = *g_wet_ground_wets;
    const WetGroundDries dry_by = *g_wet_ground_dries;
    const float least_rain = g_wet_ground->least_rain;
    const float soaks = std::max(settings.buildup, EPS_S);
    const float dries = soaks * std::max(settings.dry, EPS_S);
    // A mild day with a light wind and no sun is the measure of all of it.
    const float warmth = clampr(powf(2.f, (step.temperature - dry_by.mild) / dry_by.doubles_by), dry_by.warmth.x, dry_by.warmth.y);
    const float sun = std::max(step.to_sun.y, 0.f) * step.clear;
    const bool frozen = step.temperature < 0.f;
    const float seconds = step.seconds;

    for (int row = 0; row < m_plan.depth; ++row)
    {
        const float z = m_plan.corner.y + (float(row) + 0.5f) * m_plan.cell;
        for (int column = 0; column < m_plan.width; ++column)
        {
            Cell& cell = m_cells[size_t(row) * size_t(m_plan.width) + size_t(column)];
            GroundWet& wet = cell.wet;
            const float x = m_plan.corner.x + (float(column) + 0.5f) * m_plan.cell;
            wet.rain = step.liquid * (map ? step.rain.At(x, z, *map) : std::max(step.rain.asked, step.rain.FromStorm(x, z)));
            if (wet.rain > least_rain)
            {
                const float wets = seconds * (wet_by.least + wet_by.by_rain * wet.rain);
                wet.film = std::min(wet.film + wets * wet_by.film / soaks, 1.f);
                wet.soak = std::min(wet.soak + wets / soaks, 1.f);
                wet.pool = std::min(wet.pool + seconds * wet.rain * wet_by.pool / soaks, 1.f);
            }
            else if (!frozen)
            {
                const float dried =
                    seconds * warmth * (dry_by.still + dry_by.by_wind * std::min(step.wind_ms * cell.wind, dry_by.wind_most) + sun * cell.sun);
                wet.film = std::max(wet.film - dried * dry_by.film / dries, 0.f);
                wet.soak = std::max(wet.soak - dried / dries, 0.f);
                wet.pool = std::max(wet.pool - dried * dry_by.pool / dries, 0.f);
            }
        }
    }
}

bool GroundGrid::Pack(GroundCells& cells) const
{
    cells.resize(m_cells.size());
    bool wet = false;
    for (size_t i = 0; i < m_cells.size(); ++i)
    {
        const GroundWet& cell = m_cells[i].wet;
        cells[i] = pack(cell);
        wet |= cell.film > 0.f || cell.soak > 0.f || cell.pool > 0.f;
    }
    return wet;
}

// ---- The work of the background -------------------------------------------------------------

struct GroundWater::Work
{
    // Given to it.
    xr_vector<GroundStep> steps; // the last one is under the weather of now
    OpennessFrame open;
    GroundSettings settings;
    GroundPlan plan;
    std::optional<SavedGround> saved;
    bool anew{};

    // Its own.
    GroundGrid grid;
    int row{};
    RainMap past;
    xr_vector<xr_shared_ptr<GroundCells>> buffers;
    xr_vector<xr_shared_ptr<RainMap>> maps;

    // What it comes to: `ground` holds the last one told until then.
    GroundWetFrame ground;
    bool dries{};
    bool changed{};

    void Run();
    void Tell();
};

void GroundWater::Work::Run()
{
    if (anew)
    {
        grid.Lay(plan);
        if (saved)
            grid.Put(*saved);
        saved.reset();
        row = 0;
    }

    const GroundStep& now = steps.back();
    if (now.rain.HasGaps())
    {
        const Fvector2 corner = RainMap::CornerAbout(now.rain.eye, now.rain.drift);
        if (!ground.rain_map || ground.rain_map->corner.x != corner.x || ground.rain_map->corner.y != corner.y)
        {
            const xr_shared_ptr<RainMap> map = spare(maps);
            map->Fill(corner);
            ground.rain_map = map;
        }
    }

    // A stretch of the past sees the wind and the sun of its middle, the ground of now a part of its cells at a time.
    if (anew || steps.size() > 1)
        grid.Expose(open, steps[(steps.size() - 1) / 2], 0, plan.depth);
    else
    {
        const int part = g_wet_ground->exposed_part;
        const int rows = std::min((plan.depth + part - 1) / part, plan.depth - row);
        grid.Expose(open, now, row, rows);
        row = row + rows < plan.depth ? row + rows : 0;
    }

    const Fvector2 middle{plan.corner.x + 0.5f * float(plan.width) * plan.cell, plan.corner.y + 0.5f * float(plan.depth) * plan.cell};
    for (const GroundStep& step : steps)
    {
        const RainMap* map = nullptr;
        if (step.rain.HasGaps())
        {
            if (&step == &now)
                map = ground.rain_map.get();
            else
            {
                past.Fill(RainMap::CornerAbout(middle, step.rain.drift));
                map = &past;
            }
        }
        grid.Pass(step, map, settings);
    }
    Tell();
    open = {};
}

void GroundWater::Work::Tell()
{
    const xr_shared_ptr<GroundCells> packed = spare(buffers);
    dries = grid.Pack(*packed);
    const GroundCells& cells = *packed;

    const u32 first = cells.front();
    const bool alike = std::all_of(cells.begin(), cells.end(), [first](u32 word) { return word == first; });
    changed = ground.plan != plan || bool(ground.cells) == alike || (alike ? ground.alike != unpack(first) : *ground.cells != cells);
    if (!changed)
        return;

    ground.plan = plan;
    ground.alike = alike ? unpack(first) : GroundWet{};
    if (alike)
    {
        ground.cells.reset();
        ground.most = ground.alike;
        return;
    }
    ground.cells = packed;
    GroundWet most;
    for (const u32 word : cells)
        most = most_of(most, unpack(word));
    ground.most = most;
}

// ---- The owner ------------------------------------------------------------------------------

float look_after(const float look, const float target, const bool falls, const float temperature, const float seconds, const GroundSettings& settings)
{
    if (!falls && temperature >= 0.f)
        return look;
    const float fades = std::max(settings.buildup * settings.dry, EPS_S) * g_wet_ground_dries->look;
    return std::max(falls ? target : 0.f, look - std::max(seconds, 0.f) / fades);
}

// Where it falls the most, without a storm's.
static float heaviest(const RainFrame& rain) { return rain.HasGaps() ? rain.top : rain.asked; }

GroundWater::GroundWater() : m_work(xr_make_unique<Work>()) {}
GroundWater::~GroundWater() { Finish(); }

void GroundWater::Finish()
{
    if (!m_busy)
        return;
    TaskScheduler->Wait(m_job);
    Take();
}

void GroundWater::Take()
{
    m_busy = false;
    const float look = m_ground.look;
    m_ground = m_work->ground;
    m_ground.look = look;
    m_dries = m_work->dries;
    m_interval = m_work->changed ? g_wet_ground->step_every : g_wet_ground->still_every;
}

void GroundWater::Reset()
{
    Finish();
    m_work = xr_make_unique<Work>();
    m_ground = {};
    m_now = {};
    m_begun = m_dries = false;
    m_waiting = 0.f;
    m_saved.reset();
}

void GroundWater::Restore(std::optional<SavedGround>&& saved)
{
    Reset();
    m_saved = std::move(saved);
}

// The steps from so many seconds ago up to now. The climate knows the weather of any hour; without it the hours before
// were as this one is, with its `target`.
void GroundWater::Replay(const GroundStep& now, float seconds, float target, const WindFrame& wind, const Weather& weather, bool climate)
{
    const float deck = wind.aloft_ms;
    const Fvector2 deck_way{_sin(wind.dir_aloft), _cos(wind.dir_aloft)};
    const float day = da_season_day();
    const double game_s = double(m_game_ms) * 0.001;
    const float game_rate = g_wet_ground->game_rate, least_rain = g_wet_ground->least_rain;
    const auto add = [&](float length, float ago)
    {
        GroundStep& step = m_work->steps.emplace_back(now);
        step.seconds = length;
        step.rain.drift.x -= deck_way.x * deck * ago;
        step.rain.drift.y -= deck_way.y * deck * ago;
        step.to_sun = way_to_sun(weather, ago * game_rate);
        if (!climate)
        {
            m_ground.look = look_after(m_ground.look, target, target > 0.f, step.temperature, length, ground_settings);
            return;
        }
        SDaClimateSample air;
        da_climate_sample((game_s - double(ago * game_rate)) / double(day_seconds), day, air);
        step.rain.Ask(clampr(air.precip, 0.f, 1.f));
        step.rain.clouds = m_work->open.map ? 1.f : 0.f;
        step.rain.front = {};
        step.liquid = 0.5f * float(air.phase);
        step.temperature = air.t_air;
        step.wind_ms = air.wind_ms;
        step.clear = 1.f - clampr(air.cloud, 0.f, 1.f);
        const float wets = heaviest(step.rain) * step.liquid;
        m_ground.look = look_after(m_ground.look, std::min(wets, 1.f), wets > least_rain, step.temperature, length, ground_settings);
    };

    const float by_step = g_wet_ground_past->by_step;
    if (const float before = seconds - by_step; before > 0.f)
        add(before, by_step + 0.5f * before);
    const float last = std::min(seconds, by_step);
    const int count = iCeil(last / g_wet_ground_past->step);
    const float each = last / float(count);
    for (int i = count; i > 0; --i)
        add(each, (float(i) - 0.5f) * each);
}

void GroundWater::Update(
    const RainFrame& rain, const OpennessFrame& open, const WindFrame& wind, const Weather& weather, u64 game_ms, float delta)
{
    if (m_busy && TaskScheduler->IsFinished(m_job))
        Take();

    const GroundPlan plan = GroundPlan::Over(open.map);
    const bool begins = !m_begun || (!m_busy && m_work->plan != plan);
    const WetGround& law = *g_wet_ground;
    // (A clock that was set back has gone no farther than the frame.)
    const auto since = [&](u64 then) { return float(double(s64(game_ms - then)) * 0.001 / double(law.game_rate)); };
    if (begins)
        m_waiting = m_saved ? std::max(since(m_saved->game_ms), 0.f) : g_wet_ground_past->unknown;
    else
        m_waiting += std::max(delta, since(m_game_ms));
    m_game_ms = game_ms;

    const bool climate = da_climate_outdoors() && !weather.EffectRules();
    GroundStep now;
    now.rain = rain;
    now.liquid = clampr(da_precip().liquid, 0.f, 1.f);
    const float falling = std::max(heaviest(rain), *std::max_element(rain.front.rain.begin(), rain.front.rain.end())) * now.liquid;
    const bool falls = falling > law.least_rain;

    float target = 0.f;
    if (falls)
        target = std::min(weather.now.wetness * now.liquid * (rain.HasGaps() ? rain.top / rain.asked : 1.f), 1.f);
    if (begins)
        m_ground.look = m_saved ? m_saved->look : climate ? 0.f : falls ? target : law.look_unknown;
    else
        m_ground.look = look_after(m_ground.look, target, falls, da_precip().air_temp, delta, ground_settings);

    const auto map_is_old = [&]
    {
        const Fvector2 corner = RainMap::CornerAbout(rain.eye, rain.drift);
        return !m_ground.rain_map || m_ground.rain_map->corner.x != corner.x || m_ground.rain_map->corner.y != corner.y;
    };
    const bool leaps = m_waiting > g_wet_ground_past->from;
    if (!begins && !leaps && !falls && !m_dries && m_ground.most.rain <= 0.f)
        m_waiting = 0.f; // Nothing is wet and nothing falls.
    if (!m_busy && (begins || leaps || (m_waiting > 0.f && m_waiting >= m_interval) || (rain.HasGaps() && map_is_old())))
    {
        now.temperature = da_precip().air_temp;
        now.wind_ms = wind.SpeedMs();
        now.wind_heading = wind.dir;
        now.clear = 1.f - clampr(climate ? da_climate_now().cloud : weather.now.clouds_color.w, 0.f, 1.f);
        now.to_sun = way_to_sun(weather, 0.f);

        Work& work = *m_work;
        work.open = open;
        work.settings = ground_settings;
        work.plan = plan;
        work.anew = begins;
        if (begins)
            work.saved = std::move(m_saved);
        m_saved.reset();
        work.steps.clear();
        if (leaps)
            Replay(now, m_waiting, target, wind, weather, climate);
        else
            now.seconds = m_waiting;
        work.steps.push_back(now);

        m_begun = true;
        m_waiting = 0.f;
        m_busy = true;
        m_job = TaskScheduler->AddJob(JobPriority::Normal, "ground water", [&work] { work.Run(); });
        // The first picture of a level is of its own ground.
        if (begins)
            Finish();
    }

    if (std::max({m_ground.most.film, m_ground.most.soak, m_ground.most.pool}) < law.dry_under && !falls && !m_busy)
        m_ground.look = 0.f;
    m_now = m_ground;
    if (const float force = ground_settings.force; force > 0.f)
    {
        m_now.cells.reset();
        m_now.alike = m_now.most = {force, force, force, rain.here * now.liquid};
        m_now.look = std::max(m_now.look, force);
    }
}
} // namespace env
