// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level/SnowGround.h"

#include "xrEngine/da_snow_field.h"

#include <algorithm>

namespace snow
{
namespace
{
constexpr u32 no_part = u32(-1);

// Texels without a value take the mean of the valid ones round them, coarser and coarser until every hole is covered.
void fill_holes(const Grid& grid, xr_vector<float>& values, xr_vector<u8> valid)
{
    struct Coarse
    {
        int nx, nz;
        xr_vector<float> values;
        xr_vector<u8> valid;
    };
    xr_vector<Coarse> levels;
    levels.push_back({grid.nx, grid.nz, std::move(values), std::move(valid)});
    for (;;)
    {
        const Coarse& fine = levels.back();
        if (std::ranges::find(fine.valid, u8(0)) == fine.valid.end() || (fine.nx <= 1 && fine.nz <= 1))
            break;
        Coarse next;
        next.nx = (fine.nx + 1) / 2;
        next.nz = (fine.nz + 1) / 2;
        next.values.assign(size_t(next.nx) * next.nz, 0.f);
        next.valid.assign(size_t(next.nx) * next.nz, 0);
        for (int z = 0; z < next.nz; ++z)
            for (int x = 0; x < next.nx; ++x)
            {
                float sum = 0.f;
                int count = 0;
                for (int sz = z * 2; sz < std::min(z * 2 + 2, fine.nz); ++sz)
                    for (int sx = x * 2; sx < std::min(x * 2 + 2, fine.nx); ++sx)
                        if (const size_t from = size_t(sz) * fine.nx + sx; fine.valid[from])
                        {
                            sum += fine.values[from];
                            ++count;
                        }
                if (count)
                {
                    next.values[size_t(z) * next.nx + x] = sum / float(count);
                    next.valid[size_t(z) * next.nx + x] = 1;
                }
            }
        levels.push_back(std::move(next));
    }
    for (size_t level = levels.size() - 1; level > 0; --level)
    {
        const Coarse& coarse = levels[level];
        Coarse& fine = levels[level - 1];
        for (int z = 0; z < fine.nz; ++z)
            for (int x = 0; x < fine.nx; ++x)
            {
                const size_t to = size_t(z) * fine.nx + x, from = size_t(z / 2) * coarse.nx + size_t(x / 2);
                if (fine.valid[to] || !coarse.valid[from])
                    continue;
                fine.values[to] = coarse.values[from];
                fine.valid[to] = 1;
            }
    }
    values = std::move(levels.front().values);
}

class GroundFinder
{
public:
    GroundFinder(const Grid& grid, const SkyView& view, const GroundNumbers& limits)
        : g(grid), sky(view), numbers(limits), joints(grid.size(), 0), under(grid.size(), on_solid),
          part_of(grid.size(), no_part), seen(grid.size(), 0)
    {
    }

    Ground find()
    {
        join();
        find_rooms();
        find_roofs();
        make_parts();
        walk_rims();
        judge();
        Ground found;
        lay(found);
        tell_stands(found);
        return found;
    }

private:
    enum Joint : u8
    {
        joint_x = 1 << 0, // the surface goes on to the next texel in x
        joint_z = 1 << 1,
    };
    enum Under : u8
    {
        on_solid,
        on_room, // a floor lies well under the surface
        roof, // and the surface ends in the air rather than goes on as the ground
    };
    // A piece of the surface that goes on without a wall, a roof apart from what it meets.
    struct Part
    {
        u32 texels{}, told{}, over{}; // all, those the level's description has for its ground, and those well over it
        u32 falls{}, rises{}; // the sides of its rim's texels, by what lies behind them
        float drop{}; // the sum of the falls
        bool ground{};
    };

    [[nodiscard]] bool solid(size_t i) const { return sky.top[i] > no_surface; }
    [[nodiscard]] bool is_told(size_t i) const { return sky.terrain[i].x <= sky.terrain[i].y; }
    // The ground of level.details is kept by 2 m and by 20 cm, off a terrain simpler than what is drawn over it: a surface
    // near to it is what it means, and one well over it is not.
    [[nodiscard]] bool told_as_ground(size_t i) const
    {
        return is_told(i) && sky.top[i] >= sky.terrain[i].x - numbers.told_within &&
            sky.top[i] <= sky.terrain[i].y + numbers.told_within;
    }

    // The four sides of a texel: visit(the texel behind it, whether the surface goes on there).
    template <typename Visit>
    void each_side(size_t i, const Visit& visit) const
    {
        const size_t row = size_t(g.nx);
        const int x = int(i % row), z = int(i / row);
        if (x + 1 < g.nx)
            visit(i + 1, bool(joints[i] & joint_x));
        if (x > 0)
            visit(i - 1, bool(joints[i - 1] & joint_x));
        if (z + 1 < g.nz)
            visit(i + row, bool(joints[i] & joint_z));
        if (z > 0)
            visit(i - row, bool(joints[i - row] & joint_z));
    }

    // Whether the step between two neighbours is what ground does: as steep as both their slopes say, or a kerb.
    [[nodiscard]] bool goes_on(size_t i, size_t j, float Fvector2::*axis) const
    {
        if (!solid(i) || !solid(j))
            return false;
        const float step = sky.top[j] - sky.top[i];
        if (_abs(step) <= numbers.kerb)
            return true;
        if (_abs(step) > numbers.slope * g.texel)
            return false;
        const float here = sky.slope[i].*axis * g.texel, there = sky.slope[j].*axis * g.texel;
        return step >= std::min(here, there) - numbers.agree && step <= std::max(here, there) + numbers.agree;
    }

    [[nodiscard]] bool walked(size_t i) const { return solid(i) && da_snow_walkable(sky.top[i], sky.walk[i]); }

    void join()
    {
        parallel_rows(g.nz, [&](int z) {
            for (int x = 0; x < g.nx; ++x)
            {
                const size_t i = g.at(x, z);
                const auto to = [&](size_t j, float Fvector2::*axis, u8 link) {
                    // (up steps the AI goes where their flat treads say nothing)
                    return goes_on(i, j, axis) || ((sky.links[i] & link) && walked(i) && walked(j));
                };
                u8 made = 0;
                if (x + 1 < g.nx && to(i + 1, &Fvector2::x, links_high_x))
                    made |= joint_x;
                if (z + 1 < g.nz && to(i + size_t(g.nx), &Fvector2::y, links_high_z))
                    made |= joint_z;
                joints[i] = made;
            }
        });
    }

    void find_rooms()
    {
        for (size_t i = 0; i < g.size(); ++i)
            if (solid(i) && sky.top[i] - sky.floor[i] > numbers.room && !told_as_ground(i))
                under[i] = on_room;
        // The rim of a roof stands on its walls, with no floor under it.
        xr_vector<size_t> rim;
        for (u32 round = 0; round < numbers.roof_edge; ++round)
        {
            rim.clear();
            for (size_t i = 0; i < g.size(); ++i)
                if (under[i] == on_room)
                    each_side(i, [&](size_t j, bool on) {
                        if (on && under[j] == on_solid && !told_as_ground(j) && falls_away(j))
                            rim.push_back(j);
                    });
            for (const size_t i : rim)
                under[i] = on_room;
        }
    }

    [[nodiscard]] bool falls_away(size_t i) const
    {
        bool falls = false;
        each_side(i, [&](size_t j, bool on) { falls |= !on && solid(j) && sky.top[j] < sky.top[i]; });
        return falls;
    }

    // A surface over a room is a roof or a deck where more of its rim falls than goes on as the ground: a house dug into
    // a hill, whose roof the slope runs on to, and a bridge between its two banks. A street over a cellar goes on.
    void find_roofs()
    {
        size_t all = 0;
        for (size_t i = 0; i < g.size(); ++i)
            all += solid(i) ? 1 : 0;
        xr_vector<u8> met(g.size(), 0);
        xr_vector<size_t> region, stack;
        for (size_t start = 0; start < g.size(); ++start)
        {
            if (under[start] != on_room || met[start])
                continue;
            region.clear();
            stack.assign(1, start);
            met[start] = 1;
            size_t falls = 0, rises = 0, on_ground = 0;
            while (!stack.empty())
            {
                const size_t i = stack.back();
                stack.pop_back();
                region.push_back(i);
                each_side(i, [&](size_t j, bool on) {
                    if (!solid(j))
                        return;
                    if (!on)
                        ++(sky.top[j] < sky.top[i] ? falls : rises);
                    else if (under[j] == on_solid)
                        ++on_ground;
                    else if (!met[j])
                    {
                        met[j] = 1;
                        stack.push_back(j);
                    }
                });
            }
            // (over half a level it is the level itself, with something under all of it)
            if (falls > on_ground && falls * numbers.roof_falls > falls + rises + on_ground && region.size() * 2 < all)
                for (const size_t i : region)
                    under[i] = roof;
        }
    }

    void make_parts()
    {
        xr_vector<size_t> stack;
        for (size_t start = 0; start < g.size(); ++start)
        {
            if (!solid(start) || under[start] == roof || part_of[start] != no_part)
                continue;
            const u32 name = u32(parts.size());
            Part part;
            stack.assign(1, start);
            part_of[start] = name;
            while (!stack.empty())
            {
                const size_t i = stack.back();
                stack.pop_back();
                ++part.texels;
                part.told += told_as_ground(i) ? 1 : 0;
                part.over += is_told(i) && sky.top[i] > sky.terrain[i].y + numbers.told_beneath ? 1 : 0;
                each_side(i, [&](size_t j, bool on) {
                    if (on && under[j] != roof && part_of[j] == no_part)
                    {
                        part_of[j] = name;
                        stack.push_back(j);
                    }
                });
            }
            parts.push_back(part);
        }
    }

    void walk_rims()
    {
        const auto falls = [this](u32 part, float drop) {
            if (part == no_part)
                return;
            ++parts[part].falls;
            parts[part].drop += drop;
        };
        const auto side = [&](size_t i, size_t j, bool on) {
            if (part_of[i] == part_of[j] || !solid(i) || !solid(j))
                return;
            if (on)
            {
                // What goes on into a roof hangs in the air with it.
                const bool first = part_of[i] == no_part;
                const size_t of_roof = first ? i : j;
                falls(part_of[first ? j : i], std::max(sky.top[of_roof] - sky.floor[of_roof], numbers.room));
                return;
            }
            const float drop = sky.top[i] - sky.top[j];
            falls(part_of[drop > 0.f ? i : j], _abs(drop));
            if (const u32 lower = part_of[drop > 0.f ? j : i]; lower != no_part)
                ++parts[lower].rises;
        };
        for (int z = 0; z < g.nz; ++z)
            for (int x = 0; x < g.nx; ++x)
            {
                const size_t i = g.at(x, z);
                if (x + 1 < g.nx)
                    side(i, i + 1, bool(joints[i] & joint_x));
                if (z + 1 < g.nz)
                    side(i, i + size_t(g.nx), bool(joints[i] & joint_z));
            }
    }

    void judge()
    {
        for (Part& part : parts)
        {
            const bool large = float(part.texels) * g.texel * g.texel >= numbers.object_area;
            if (large && part.told * 2 >= part.texels)
                part.ground = true;
            else if (large && part.over * 2 >= part.texels)
                part.ground = false;
            else
                part.ground = part.falls * 2 <= part.falls + part.rises ||
                    (large && part.drop <= numbers.terrace * float(part.falls));
        }
        // Whatever is under it and round it, the greatest is the land.
        const auto land = std::ranges::max_element(parts, {}, [](const Part& part) { return part.texels - part.over; });
        if (land != parts.end())
            land->ground = true;
        for (size_t i = 0; i < g.size(); ++i)
            seen[i] = part_of[i] != no_part && parts[part_of[i]].ground;
    }

    void lay(Ground& found)
    {
        xr_vector<float>& height = found.height;
        height.assign(g.size(), 0.f);
        xr_vector<u8> known(seen);
        xr_vector<size_t> covered;
        for (size_t i = 0; i < g.size(); ++i)
        {
            if (seen[i])
                height[i] = sky.top[i];
            else if (solid(i))
                covered.push_back(i);
            else if (is_told(i))
            {
                height[i] = 0.5f * (sky.terrain[i].x + sky.terrain[i].y);
                known[i] = 1;
            }
        }
        fill_holes(g, height, std::move(known));

        // Every texel under a cover the mean of its neighbours, again and again: from the ground on one side of a house to
        // that on the other without the squares of the filling.
        for (u32 pass = 0; pass < numbers.evened; ++pass)
            for (size_t k = 0; k < covered.size(); ++k)
            {
                const size_t i = covered[pass & 1 ? covered.size() - 1 - k : k];
                float sum = 0.f;
                int count = 0;
                each_side(i, [&](size_t j, bool) {
                    sum += height[j];
                    ++count;
                });
                if (count)
                    height[i] = hold(i, sum / float(count));
            }

        // What lies on the ground, or under what was thought to be it, is the ground.
        for (const size_t i : covered)
            if (sky.top[i] - height[i] <= da_snow_cover_over)
            {
                height[i] = sky.top[i];
                seen[i] = 1;
            }
            else
                ++found.elevated;
        for (const u8 is : seen)
            found.texels += is;
        for (const Part& part : parts)
            found.parts += part.ground ? 1 : 0;
    }

    // Where the level's description is about right for the ground round a cover, it is right under it too.
    [[nodiscard]] float hold(size_t i, float y) const
    {
        if (!is_told(i))
            return y;
        const float exactly = numbers.told_exactly;
        const float within = clampr(y, sky.terrain[i].x - exactly, sky.terrain[i].y + exactly);
        return _abs(within - y) <= numbers.told_within ? within : y;
    }

    // The surface of a texel of the ground, carried on to a place beside it.
    [[nodiscard]] float carried(int x, int z, const Fvector2& to) const
    {
        const size_t i = g.at(x, z);
        const auto rise = [this](float slope) { return clampr(slope, -numbers.slope, numbers.slope); };
        return sky.top[i] + rise(sky.slope[i].x) * (to.x - g.cx(x)) + rise(sky.slope[i].y) * (to.y - g.cz(z));
    }

    // On the ground's own texels only what is narrower than they are stands over it: the highest place of a texel is held
    // against every piece of ground round it, for the far side of a kerb or of a bank is no object.
    void tell_stands(Ground& found) const
    {
        found.stands.assign(g.size(), 0);
        parallel_rows(g.nz, [&](int z) {
            for (int x = 0; x < g.nx; ++x)
            {
                const size_t i = g.at(x, z);
                if (!solid(i))
                    continue;
                const auto over = [&](int xx, int zz) {
                    return sky.high[i] - carried(xx, zz, sky.high_at[i]) > da_snow_cover_over;
                };
                bool stands = !seen[i] || over(x, z);
                for (int dz = -1; seen[i] && stands && dz <= 1; ++dz)
                    for (int dx = -1; stands && dx <= 1; ++dx)
                        stands = !g.has(x + dx, z + dz) || !seen[g.at(x + dx, z + dz)] || over(x + dx, z + dz);
                found.stands[i] = stands;
            }
        });
    }

    const Grid& g;
    const SkyView& sky;
    const GroundNumbers& numbers;
    xr_vector<u8> joints; // Joint
    xr_vector<u8> under; // Under
    xr_vector<u32> part_of;
    xr_vector<Part> parts;
    xr_vector<u8> seen; // 1 where the sky sees the ground
};
} // namespace

Ground find_ground(const Grid& grid, const SkyView& sky, const GroundNumbers& numbers)
{
    return GroundFinder(grid, sky, numbers).find();
}
} // namespace snow
