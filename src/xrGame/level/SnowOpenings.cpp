// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level/SnowOpenings.h"

#include "xrEngine/da_snow_field.h"

#include <algorithm>
#include <cstdlib>

namespace snow
{
namespace
{
struct Way
{
    int dx, dz;
};
constexpr Way four_ways[]{{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

constexpr float jamb = 0.3f;  // what a wall is uneven by
constexpr float lean = 1.2f;  // and how far it leaves the square of the grid, a metre of it
constexpr int wall_enough = 5; // samples of wall on both sides of an opening together: a colonnade's posts are narrower
constexpr int wall_most = 6;

// The coordinate along the rays of a front, and the one across them.
int along(const Front& front) { return four_ways[front.way].dx ? front.x : front.z; }
int across(const Front& front) { return four_ways[front.way].dx ? front.z : front.x; }

// The wall of a building as the rays of a row of neighbouring fronts see it from outside, by samples along it. Depths are
// metres of the level along the rays, greater farther in.
class WallView
{
public:
    WallView(const Grid& grid, std::span<const u8> roofed, std::span<const u8> links, const OpeningNumbers& numbers)
        : g(grid), roofs(roofed), goes(links), limits(numbers), step(grid.texel / float(Front::places)),
          least(std::max(iCeil(numbers.narrowest / step), 1)), most(iFloor(numbers.widest / step))
    {
    }

    void look(std::span<const Front* const> row, Openings& found)
    {
        count = int(row.size() * Front::places);
        if (count < wall_enough + least)
            return;
        fronts = row;
        const Way way = four_ways[row.front()->way];
        side = way.dx + way.dz;
        in_x = way.dx != 0;
        lowest.assign(size_t(count), no_height);
        line.assign(size_t(count), 0.f);
        for (size_t height = 0; height < Front::heights.size(); ++height)
            look_at(height);
        for (int s = 0; s < count; ++s)
        {
            if (lowest[s] == no_height)
                continue;
            // The sill is under the lowest ray that came in, and over the next one below.
            const float sill = lowest[s] ? Front::heights[lowest[s] - 1] : 0.f;
            const Front& front = *fronts[size_t(s) / Front::places];
            const Fvector from = front.from(g, u32(s) % Front::places, 0);
            const float in = float(side) * line[s];
            found.samples.push_back({in_x ? Fvector2{in, from.z} : Fvector2{from.x, in},
                std::max(sill - limits.sill, limits.trodden)});
            found.count += s && lowest[s - 1] != no_height ? 0 : 1;
        }
    }

private:
    static constexpr size_t no_height = Front::heights.size();

    [[nodiscard]] bool meets(int s) const { return free[s] < Front::reach; }
    [[nodiscard]] bool same_wall(int s, int next) const
    {
        return meets(s) && meets(next) && _abs(depth[next] - depth[s]) <= lean * step + jamb;
    }
    // The samples of the wall that ends at `s`, back from it (to = -1) or on (to = 1).
    [[nodiscard]] int wall_from(int s, int to) const
    {
        int samples = 1;
        while (samples < wall_most && s + to >= 0 && s + to < count && same_wall(s, s + to))
        {
            s += to;
            ++samples;
        }
        return samples;
    }

    // Whether the walls that end at `last` and begin at `again` are one with a gap in it.
    [[nodiscard]] bool one_wall(int last, int again) const
    {
        const int before = wall_from(last, -1), after = wall_from(again, 1);
        if (before + after < wall_enough)
            return false;
        // The longer of the two says where it goes.
        const float turn = before >= after ? (depth[last] - depth[last - (before - 1)]) / float(before - 1) :
                                             (depth[again + after - 1] - depth[again]) / float(after - 1);
        const float gap = float(again - last);
        return _abs(depth[again] - depth[last] - turn * gap) <= jamb + 0.05f * gap;
    }

    void look_at(size_t height)
    {
        free.resize(size_t(count));
        depth.resize(size_t(count));
        for (int s = 0; s < count; ++s)
        {
            const Front& front = *fronts[size_t(s) / Front::places];
            free[s] = front.free[size_t(s) % Front::places][height];
            depth[s] = float(side) * (in_x ? g.cx(front.x) : g.cz(front.z)) + free[s];
        }
        for (int s = 0; s + 1 < count;)
        {
            if (!meets(s) || same_wall(s, s + 1))
            {
                ++s;
                continue;
            }
            int again = s + 2;
            while (again < count && again - s - 1 <= most && !(meets(again) && one_wall(s, again)))
                ++again;
            if (again >= count || again - s - 1 > most)
            {
                ++s;
                continue;
            }
            for (int in = s + 1; again - s - 1 >= least && in < again; ++in)
            {
                const float wall = depth[s] + (depth[again] - depth[s]) * float(in - s) / float(again - s);
                if (lowest[in] == no_height && comes_in(in, wall))
                {
                    lowest[in] = height;
                    line[in] = wall;
                }
            }
            s = again;
        }
    }

    // Whether there is room behind the wall's line, under the building's roof.
    [[nodiscard]] bool comes_in(int s, float wall) const
    {
        const float room = depth[s] - wall;
        if (room < limits.entered)
            return false;
        const Front& front = *fronts[size_t(s) / Front::places];
        const float needed = walked(front, wall) ? limits.entered : limits.depth;
        const int behind = texel_at(wall + needed);
        return room >= needed && has(front, behind) && roofs[at(front, behind)];
    }

    // Whether the AI walks across the line, from a texel before it to the one behind it.
    [[nodiscard]] bool walked(const Front& front, float wall) const
    {
        const int outside = texel_at(wall - 0.35f);
        int inside = texel_at(wall + 0.6f);
        if (inside == outside)
            inside += side;
        if (!has(front, outside) || !has(front, inside))
            return false;
        for (int k = outside; k != inside; k += side)
            if (!(goes[at(front, side > 0 ? k : k - 1)] & (in_x ? links_low_x : links_low_z)))
                return false;
        return true;
    }

    [[nodiscard]] int texel_at(float in) const
    {
        return iFloor((float(side) * in - (in_x ? g.x0 : g.z0)) / g.texel);
    }
    [[nodiscard]] bool has(const Front& front, int k) const { return in_x ? g.has(k, front.z) : g.has(front.x, k); }
    [[nodiscard]] size_t at(const Front& front, int k) const { return in_x ? g.at(k, front.z) : g.at(front.x, k); }

    const Grid& g;
    std::span<const u8> roofs, goes;
    const OpeningNumbers& limits;
    float step; // metres from a sample to the next
    int least, most; // samples of an opening

    std::span<const Front* const> fronts;
    int count{}, side{};
    bool in_x{};
    xr_vector<float> free, depth, line;
    xr_vector<size_t> lowest;
};
} // namespace

Fvector Front::from(const Grid& grid, u32 place, u32 height) const
{
    const float aside = ((float(place) + 0.5f) / float(places) - 0.5f) * grid.texel;
    const bool in_x = four_ways[way].dx != 0;
    return {grid.cx(x) + (in_x ? 0.f : aside), y + heights[height], grid.cz(z) + (in_x ? aside : 0.f)};
}

Fvector Front::direction() const { return {float(four_ways[way].dx), 0.f, float(four_ways[way].dz)}; }

xr_vector<Front> find_fronts(const Grid& grid, std::span<const float> base, std::span<const u8> roofed)
{
    xr_vector<Front> fronts;
    for (u8 way = 0; way < std::size(four_ways); ++way)
    {
        const auto [dx, dz] = four_ways[way];
        // (across the rays outside, along them inside: the order find_openings reads the rows in)
        for (int row = 0; row < (dx ? grid.nz : grid.nx); ++row)
            for (int k = 0; k < (dx ? grid.nx : grid.nz); ++k)
            {
                const int x = dx ? k : row, z = dx ? row : k;
                const size_t i = grid.at(x, z);
                if (roofed[i] || base[i] <= no_surface || !grid.has(x + dx, z + dz) || !roofed[grid.at(x + dx, z + dz)])
                    continue;
                Front& front = fronts.emplace_back();
                front.x = x;
                front.z = z;
                front.way = way;
                front.y = base[i];
            }
    }
    return fronts;
}

Openings find_openings(const Grid& grid, std::span<const Front> fronts, std::span<const u8> roofed,
    std::span<const u8> links, const OpeningNumbers& numbers)
{
    constexpr size_t none = size_t(-1);
    Openings found;
    WallView wall(grid, roofed, links, numbers);
    // Each front with the nearest one of the next row: an eave runs on aslant, and round the canopy of a porch.
    const int farthest = iCeil(Front::reach / grid.texel);
    xr_vector<size_t> next(fronts.size(), none);
    xr_vector<u8> follows(fronts.size(), 0);
    const auto same_row = [&](size_t a, size_t b, int apart) {
        return fronts[a].way == fronts[b].way && across(fronts[b]) - across(fronts[a]) == apart;
    };
    for (size_t row = 0; row < fronts.size();)
    {
        size_t row_end = row + 1;
        while (row_end < fronts.size() && same_row(row, row_end, 0))
            ++row_end;
        size_t next_end = row_end;
        while (next_end < fronts.size() && same_row(row, next_end, 1))
            ++next_end;
        for (size_t f = row; f < row_end; ++f)
        {
            int nearest = farthest + 1;
            for (size_t to = row_end; to < next_end; ++to)
                if (const int off = std::abs(along(fronts[to]) - along(fronts[f])); !follows[to] && off < nearest)
                {
                    nearest = off;
                    next[f] = to;
                }
            if (next[f] != none)
                follows[next[f]] = 1;
        }
        row = row_end;
    }
    xr_vector<const Front*> run;
    for (size_t start = 0; start < fronts.size(); ++start)
    {
        if (follows[start])
            continue;
        run.clear();
        for (size_t f = start; f != none; f = next[f])
            run.push_back(&fronts[f]);
        wall.look(run, found);
    }
    return found;
}

xr_vector<u8> clear_before(const Grid& grid, std::span<const Opening> openings, const OpeningNumbers& numbers)
{
    xr_vector<u8> clear(grid.size(), da_snow_no_limit);
    const float rise = std::max(numbers.rise, 0.05f), most = da_snow_clear_m(da_snow_no_limit);
    for (const Opening& opening : openings)
    {
        const float reach = numbers.pad + (most - opening.depth) / rise;
        const int x0 = std::max(iFloor(grid.fx(opening.at.x - reach)), 0);
        const int x1 = std::min(iCeil(grid.fx(opening.at.x + reach)), grid.nx - 1);
        const int z0 = std::max(iFloor(grid.fz(opening.at.y - reach)), 0);
        const int z1 = std::min(iCeil(grid.fz(opening.at.y + reach)), grid.nz - 1);
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x)
            {
                const float dx = grid.cx(x) - opening.at.x, dz = grid.cz(z) - opening.at.y;
                const float away = std::max(_sqrt(dx * dx + dz * dz) - numbers.pad, 0.f);
                const float limit = std::min(opening.depth + rise * away, most);
                u8& here = clear[grid.at(x, z)];
                here = std::min(here, u8(limit * 100.f + 0.5f));
            }
    }
    return clear;
}
} // namespace snow
