// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/WindSources.h"

#include "xrCore/Tuning.h"

#include <bit>

// The shapes, one text for the shaders and for the engine.
#include "../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_wind_core.h"
#include "../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_wind_source.h"

namespace env
{
namespace
{
struct WindSourceLaw
{
    float silent_after, same_place, same_place_by_radius, longest_frame;
    float push_reach, push_width, vortex_least, downwash_reach, downwash_halves, downwash_waves;
    void Read(const Tuning::Section& in)
    {
        in(silent_after, "silent_after");
        in(same_place, "same_place");
        in(same_place_by_radius, "same_place_by_radius");
        in(longest_frame, "longest_frame", 0.f);
        in(push_reach, "push_reach");
        in(push_width, "push_width", 0.001f);
        in(vortex_least, "vortex_least", 0.001f);
        in(downwash_reach, "downwash_reach", 0.001f);
        in(downwash_halves, "downwash_halves", 0.001f);
        in(downwash_waves, "downwash_waves");
    }
};
const Tuning::Table<WindSourceLaw> g_wind_sources{"engine_wind_sources"};

struct BlastFront
{
    float tail, width, widens, behind;
    void Read(const Tuning::Section& in)
    {
        in(tail, "tail");
        in(width, "width", 0.001f);
        in(widens, "widens", 0.f);
        in(behind, "behind");
    }
};
const Tuning::Table<BlastFront> g_blast_front{"engine_wind_sources_blast"};

// Of those that live by their times, more than any frame carries; past it the oldest goes.
constexpr size_t max_timed = 4 * WindField::max_rows;

float blast_life(const WindSource& s) { return s.radius / DA_WS_BLAST_SPEED + g_blast_front->tail; }
float blast_width(float age) { return g_blast_front->width + age * g_blast_front->widens; }

// The share of its strength a source that lives by its times has at an age; negative when it is over.
float envelope(const WindSource& s, float age)
{
    if (age < s.rise)
        return age / s.rise;
    const float past = age - s.rise - s.hold;
    if (past <= 0.f)
        return 1.f;
    return past < s.fall ? 1.f - past / s.fall : -1.f;
}

// Leaves the elements `lives` says yes to, in their order; it is asked once of each and may change it.
template <typename T, typename Fn>
void keep_if(xr_vector<T>& list, const Fn& lives)
{
    size_t kept = 0;
    for (T& one : list)
        if (lives(one))
            list[kept++] = one;
    list.resize(kept);
}
} // namespace

float WindSourceRow::Bound() const
{
    if (shape == DA_WS_VORTEX || shape == DA_WS_DOWNWASH)
        return _sqrt(reach * reach + size * size);
    return reach;
}

template <typename Fn>
void WindField::ForCells(const Fvector& pos, float reach, const Fn& fn)
{
    const int x0 = CellAt(pos.x - reach), x1 = std::min(CellAt(pos.x + reach), x0 + cells - 1);
    const int z0 = CellAt(pos.z - reach), z1 = std::min(CellAt(pos.z + reach), z0 + cells - 1);
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x)
            fn(Cell(x, z));
}

template <typename Fn>
void WindField::ForItems(u32 cell, const Fn& fn) const
{
    for (u32 i = m_first[cell]; i < m_first[cell + 1]; ++i)
        fn(i);
}

void WindField::Index()
{
    m_items.clear();
    m_rows.clear();
    if (rows.empty())
        return;
    const auto for_cells = [](const Item& item, const auto& fn)
    {
        if (item.bound > wide)
            fn(wide_cell);
        else
            ForCells(item.pos, item.bound, fn);
    };
    // Counted, summed, dealt out: a cell's items keep the order of `rows`.
    m_first.assign(size_t(wide_cell) + 2, 0u);
    for (const WindSourceRow& row : rows)
        for_cells({row.pos, row.Bound()}, [&](u32 cell) { ++m_first[cell]; });
    u32 total = 0;
    for (u32& first : m_first)
    {
        total += first;
        first = total;
    }
    m_items.resize(total);
    m_rows.resize(total);
    for (size_t i = rows.size(); i--;)
    {
        const Item item{rows[i].pos, rows[i].Bound()};
        for_cells(item, [&](u32 cell)
        {
            const u32 at = --m_first[cell];
            m_items[at] = item;
            m_rows[at] = u16(i);
        });
    }
}

Fvector WindField::PushAt(const Fvector& pos, float sky) const
{
    Fvector out{0.f, 0.f, 0.f};
    if (rows.empty())
        return out;
    const bool sides = sky >= 0.f && skies.size() == rows.size();
    const auto add = [&](u32 i)
    {
        if (!m_items[i].Holds(pos))
            return;
        const u32 at = m_rows[i];
        const WindSourceRow& row = rows[at];
        const da_wind_push push = da_wind_source_push(std::bit_cast<da_wind_src>(row), pos.x, pos.y, pos.z);
        const float when = row.shape == DA_WS_BLAST ? da_ws_blast_air(row.pos.distance_to(pos), row.to, row.size) : 1.f;
        out.mad(Fvector{push.x, push.y, push.z}, sides ? when * (1.f - _abs(sky - skies[at])) : when);
    };
    ForItems(Cell(CellAt(pos.x), CellAt(pos.z)), add);
    ForItems(wide_cell, add);
    return out;
}

bool WindField::Reaches(const Fvector& pos, float radius) const
{
    if (rows.empty())
        return false;
    bool found = false;
    const auto look = [&](u32 i) { found = found || m_items[i].Holds(pos, radius); };
    ForItems(wide_cell, look);
    // Over a wide place the rows are fewer than the cells.
    if (radius > wide)
        return found || std::ranges::any_of(rows, [&](const WindSourceRow& row) { return Item{row.pos, row.Bound()}.Holds(pos, radius); });
    if (!found)
        ForCells(pos, radius, [&](u32 cell) { ForItems(cell, look); });
    return found;
}

void WindSources::Begin(Live& live, const WindSource& source)
{
    live.what = source;
    live.start = Device.fTimeGlobal;
    // (The front starts out of sight behind the centre: the middle of the blast gets all of it too.)
    live.front = -g_blast_front->behind * blast_width(0.f);
}

void WindSources::Submit(const WindSource& source)
{
    if (source.radius <= 0.f || fis_zero(source.strength))
        return;
    if (m_timed.size() == max_timed)
        m_timed.erase(m_timed.begin());
    Begin(m_timed.emplace_back(), source);
}

void WindSources::Hold(u32 owner, const WindSource& source)
{
    if (source.radius <= 0.f)
        return;
    auto it = std::ranges::lower_bound(m_held, owner, {}, &Held::owner);
    const auto other = [&](const Held& held)
    {
        return !owner && (held.what.shape != source.shape ||
            held.what.pos.distance_to_sqr(source.pos) >=
                _sqr(std::max(g_wind_sources->same_place, g_wind_sources->same_place_by_radius * source.radius)));
    };
    while (it != m_held.end() && it->owner == owner && other(*it))
        ++it;
    if (it == m_held.end() || it->owner != owner)
    {
        it = m_held.emplace(it);
        it->owner = owner;
        Begin(*it, source);
    }
    it->what = source;
    it->said = Device.fTimeGlobal;
}

WindSourceRow WindSources::Row(Live& live, float share, float time)
{
    const WindSourceLaw& law = *g_wind_sources;
    const WindSource& s = live.what;
    const float age = time - live.start;
    WindSourceRow row;
    row.pos = s.pos;
    row.axis = s.axis;
    row.axis.normalize_safe();
    row.shape = float(s.shape);
    row.reach = s.radius;
    row.amplitude = s.strength * share;
    switch (s.shape)
    {
    case WindSource::Shape::blast:
        row.amplitude = s.strength;
        row.size = blast_width(age);
        row.from = live.front;
        row.to = live.front = DA_WS_BLAST_SPEED * age;
        break;
    case WindSource::Shape::push:
        // The width of a bump that has nothing left at the reach.
        row.reach = law.push_reach * s.radius;
        row.size = law.push_width * s.radius;
        break;
    case WindSource::Shape::pull: break;
    case WindSource::Shape::vortex: row.size = std::max(s.height, law.vortex_least); break;
    case WindSource::Shape::downwash:
        row.reach = law.downwash_reach * s.radius;
        row.size = std::max(s.height, 0.f);
        // The column widens and slows on its way down.
        row.amplitude /= 1.f + _sqr(row.size / (law.downwash_halves * s.radius));
        row.from = s.radius;
        row.to = fmodf(time * law.downwash_waves, PI_MUL_2);
        break;
    case WindSource::Shape::jet: row.size = std::max(s.height, 0.f) / s.radius; break;
    }
    return row;
}

void WindSources::Pack(float time, const Fvector& eye, WindField& field)
{
    const float silent_after = g_wind_sources->silent_after;
    const float delta = m_time < 0.f ? 0.f : clampr(time - m_time, 0.f, g_wind_sources->longest_frame);
    m_time = time;
    m_packed.clear();
    m_order.clear();
    const auto add = [&](const WindSourceRow& row)
    {
        if (_abs(row.amplitude) <= 0.001f)
            return;
        m_order.push_back({row.pos.distance_to_sqr(eye), u32(m_packed.size())});
        m_packed.push_back(row);
    };
    keep_if(m_timed, [&](Live& live)
    {
        const float age = time - live.start;
        const float share = live.what.shape == WindSource::Shape::blast ? (age > blast_life(live.what) ? -1.f : 1.f) :
                                                                         envelope(live.what, age);
        if (share < 0.f)
            return false;
        add(Row(live, share, time));
        return true;
    });
    keep_if(m_held, [&](Held& held)
    {
        const WindSource& s = held.what;
        const bool said = time - held.said < silent_after;
        if (said)
            held.level = s.rise > 0.f ? std::min(held.level + delta / s.rise, 1.f) : 1.f;
        else
            held.level = s.fall > 0.f ? held.level - delta / s.fall : 0.f;
        if (held.level <= 0.f)
            return said;
        add(Row(held, held.level, time));
        return true;
    });

    // Past the number the frame carries, the farthest are left out.
    const auto nearer = [](const Place& a, const Place& b) { return a.distance2 < b.distance2; };
    if (m_order.size() > WindField::max_rows)
    {
        std::ranges::nth_element(m_order, m_order.begin() + WindField::max_rows, nearer);
        m_order.resize(WindField::max_rows);
    }
    std::ranges::sort(m_order, nearer);
    field.rows.clear();
    field.skies.clear();
    for (const Place& place : m_order)
        field.rows.push_back(m_packed[place.row]);
    field.Index();
}
} // namespace env
