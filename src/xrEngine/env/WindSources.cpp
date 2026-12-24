// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/WindSources.h"

#include <bit>

// The shapes, one text for the shaders and for the engine.
#include "../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_wind_core.h"
#include "../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_wind_source.h"

namespace env
{
namespace
{
// An owner that has not said its source for this long has let it go.
constexpr float silent_after = 0.15f;
// After the front has reached the rim the air of a blast still swings this long.
constexpr float blast_tail = 0.85f;

float blast_life(const WindSource& s) { return s.radius / DA_WS_BLAST_SPEED + blast_tail; }
float blast_width(float age) { return 1.f + age * 1.5f; }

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
} // namespace

float WindSourceRow::Bound() const
{
    if (shape == DA_WS_VORTEX || shape == DA_WS_DOWNWASH)
        return _sqrt(reach * reach + size * size);
    return reach;
}

u32 WindField::CellOf(float x, float z)
{
    const int cx = iFloor(x * (1.f / cell_size)) & (cells - 1);
    const int cz = iFloor(z * (1.f / cell_size)) & (cells - 1);
    return u32(cz * cells + cx);
}

void WindField::Index()
{
    m_items.clear();
    if (rows.empty())
        return;
    const auto for_cells = [](const WindSourceRow& row, const auto& fn)
    {
        const float bound = row.Bound();
        const int x0 = iFloor((row.pos.x - bound) * (1.f / cell_size)), z0 = iFloor((row.pos.z - bound) * (1.f / cell_size));
        const int nx = std::min(iFloor((row.pos.x + bound) * (1.f / cell_size)) - x0 + 1, cells);
        const int nz = std::min(iFloor((row.pos.z + bound) * (1.f / cell_size)) - z0 + 1, cells);
        for (int z = 0; z < nz; ++z)
            for (int x = 0; x < nx; ++x)
                fn(u32(((z0 + z) & (cells - 1)) * cells + ((x0 + x) & (cells - 1))));
    };
    // Counted, summed, dealt out: a cell's rows keep the order of `rows`.
    m_first.assign(size_t(cells) * cells + 1, 0u);
    for (const WindSourceRow& row : rows)
        for_cells(row, [&](u32 cell) { ++m_first[cell]; });
    u32 total = 0;
    for (u32& first : m_first)
    {
        total += first;
        first = total;
    }
    m_items.resize(total);
    for (size_t i = rows.size(); i--;)
        for_cells(rows[i], [&](u32 cell) { m_items[--m_first[cell]] = u16(i); });
}

Fvector WindField::PushAt(const Fvector& pos, float sky) const
{
    Fvector out{0.f, 0.f, 0.f};
    if (rows.empty())
        return out;
    const bool sides = sky >= 0.f && skies.size() == rows.size();
    const u32 cell = CellOf(pos.x, pos.z);
    for (u32 i = m_first[cell]; i < m_first[cell + 1]; ++i)
    {
        const WindSourceRow& row = rows[m_items[i]];
        const da_wind_push push = da_wind_source_push(std::bit_cast<da_wind_src>(row), pos.x, pos.y, pos.z);
        const float when = row.shape == DA_WS_BLAST ? da_ws_blast_air(row.pos.distance_to(pos), row.to, row.size) : 1.f;
        out.mad(Fvector{push.x, push.y, push.z}, sides ? when * (1.f - _abs(sky - skies[m_items[i]])) : when);
    }
    return out;
}

bool WindField::Reaches(const Fvector& pos) const
{
    if (rows.empty())
        return false;
    const u32 cell = CellOf(pos.x, pos.z);
    for (u32 i = m_first[cell]; i < m_first[cell + 1]; ++i)
    {
        const WindSourceRow& row = rows[m_items[i]];
        if (row.pos.distance_to_sqr(pos) < _sqr(row.Bound()))
            return true;
    }
    return false;
}

bool WindField::Reaches(const Fvector& pos, float radius) const
{
    return std::any_of(rows.begin(), rows.end(),
        [&](const WindSourceRow& row) { return row.pos.distance_to_sqr(pos) < _sqr(row.Bound() + radius); });
}

void WindSources::Submit(const WindSource& source)
{
    if (source.radius <= 0.f || fis_zero(source.strength))
        return;
    Live live;
    live.what = source;
    live.start = Device.fTimeGlobal;
    // (The front starts out of sight behind the centre: the middle of the blast gets all of it too.)
    live.front = -2.f * blast_width(0.f);
    m_live.push_back(live);
}

void WindSources::Hold(u32 owner, const WindSource& source)
{
    if (source.radius <= 0.f)
        return;
    const auto same = [&](const Live& live)
    {
        if (!live.held || live.owner != owner)
            return false;
        return owner || (live.what.shape == source.shape &&
            live.what.pos.distance_to_sqr(source.pos) < _sqr(std::max(1.f, 0.5f * source.radius)));
    };
    auto it = std::find_if(m_live.begin(), m_live.end(), same);
    if (it == m_live.end())
    {
        it = m_live.emplace(m_live.end());
        it->owner = owner;
        it->held = true;
        it->start = Device.fTimeGlobal;
    }
    it->what = source;
    it->said = Device.fTimeGlobal;
}

void WindSources::Pack(float time, const Fvector& eye, WindField& field)
{
    const float delta = m_time < 0.f ? 0.f : clampr(time - m_time, 0.f, 0.1f);
    m_time = time;
    field.rows.clear();
    field.skies.clear();
    if (m_live.empty())
    {
        field.Index();
        return;
    }

    for (Live& live : m_live)
    {
        const WindSource& s = live.what;
        if (time - live.said < silent_after)
            live.level = s.rise > 0.f ? std::min(live.level + delta / s.rise, 1.f) : 1.f;
        else
            live.level = s.fall > 0.f ? live.level - delta / s.fall : 0.f;
    }
    std::erase_if(m_live, [&](const Live& live)
    {
        const float age = time - live.start;
        if (live.held)
            return live.level <= 0.f && time - live.said >= silent_after;
        return live.what.shape == WindSource::Shape::blast ? age > blast_life(live.what) : envelope(live.what, age) < 0.f;
    });

    // Past the number the frame carries, the farthest are left out.
    std::sort(m_live.begin(), m_live.end(), [&](const Live& a, const Live& b)
    {
        return a.what.pos.distance_to_sqr(eye) < b.what.pos.distance_to_sqr(eye);
    });
    if (m_live.size() > WindField::max_rows)
        m_live.resize(WindField::max_rows);

    for (Live& live : m_live)
    {
        const WindSource& s = live.what;
        const float age = time - live.start;
        WindSourceRow row;
        row.pos = s.pos;
        row.axis = s.axis;
        row.axis.normalize_safe();
        row.shape = float(s.shape);
        row.reach = s.radius;
        row.amplitude = s.strength * (live.held ? live.level : std::max(envelope(s, age), 0.f));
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
            row.reach = 1.6f * s.radius;
            row.size = 0.55f * s.radius;
            break;
        case WindSource::Shape::pull: break;
        case WindSource::Shape::vortex: row.size = std::max(s.height, 0.5f); break;
        case WindSource::Shape::downwash:
            row.reach = 3.f * s.radius;
            row.size = std::max(s.height, 0.f);
            // The column widens and slows on its way down: from four radii up half of it is left.
            row.amplitude /= 1.f + _sqr(row.size / (4.f * s.radius));
            row.from = s.radius;
            row.to = fmodf(time * 11.f, PI_MUL_2);
            break;
        case WindSource::Shape::jet: row.size = std::max(s.height, 0.f) / s.radius; break;
        }
        if (_abs(row.amplitude) > 0.001f)
            field.rows.push_back(row);
    }
    field.Index();
}
} // namespace env
