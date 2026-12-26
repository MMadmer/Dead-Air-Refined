// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Show.h"

#include "xrEffects/Program/Tables.h"

#include "xrCore/Memory/Scratch.h"
#include "xrCore/Threading/ParallelFor.hpp"

#include <algorithm>
#include <bit>
#include <chrono>

namespace effects
{
namespace
{
constexpr Cell whole(const u8 column) { return {Cell::Whole, column}; }
constexpr Cell halves(const u8 first, const u8 second = Cell::none) { return {Cell::Halves, first, second}; }
constexpr Cell given{Cell::Given};

// Columns are those of Records.cpp, in their order.
constexpr Cell sprite_cells[cells_in_record]{
    whole(0), whole(1), whole(2), given,  // the place, the number of the draw
    halves(9, 10), halves(11, 12),        // the colour
    halves(3, 4), halves(5, 13),          // along, the frame
    halves(6, 7), halves(8),              // across
    halves(14, 15), halves(16, 17),       // the texture's part
    halves(18, 19), halves(20, 21),       // the material's four
    halves(22, 23), halves(24)};          // the velocity
constexpr Cell ribbon_cells[cells_in_record]{
    whole(0), whole(1), whole(2), whole(3), // the place, the width
    halves(4, 5), halves(6, 7),             // the colour
    halves(15, 16), halves(17, 18),         // the material's four
    halves(8, 9), halves(10, 11),           // the facing, the twist
    whole(14), whole(12), whole(13),        // the way along, the ribbon, the order
    given, {}, {}};
constexpr Cell mesh_cells[cells_in_record]{
    whole(0), whole(1), whole(2), given,
    halves(3, 4), halves(5, 6),     // the turn
    halves(7, 8), halves(9, 15),    // the scale, the frame
    halves(10, 11), halves(12, 13), // the colour
    halves(19, 20), halves(21, 22), // the material's four
    halves(16, 17), halves(18, 23), // the velocity, which of the motions
    whole(14), whole(24)};          // which of the meshes, how far the motion is
constexpr Cell light_cells[cells_in_record]{
    whole(0), whole(1), whole(2), whole(6), // the place, the radius
    whole(3), whole(4), whole(5), whole(7), // the colour, the falloff
    whole(8), given};
constexpr Cell decal_cells[cells_in_record]{
    whole(0), whole(1), whole(2), given,
    halves(3, 4), halves(5, 6),     // the turn
    halves(7, 8), halves(9, 14),    // the size, the frame
    halves(10, 11), halves(12, 13), // the colour
    halves(15, 16), halves(17, 18)};
constexpr Cell volume_cells[cells_in_record]{
    whole(0), whole(1), whole(2), whole(3), // the place, the radius
    halves(4, 5), halves(6, 7),             // the colour
    halves(8, 9), halves(10, 11), given};   // the glow, the falloff
constexpr Cell field_cells[]{halves(0, 1), halves(2, 3), halves(4, 5), halves(6, 7)}; // the glow, the density, the colour
constexpr Cell sheet_cells[]{
    whole(0), whole(1), whole(2), halves(7, 8), // the place, the texture's
    halves(3, 4), halves(5, 6), halves(9, 10), {}}; // the colour, the material's two

// Of a ribbon's record, by the cells above.
constexpr u32 ribbon_along = 10, ribbon_name = 11, ribbon_order = 12;

// By the upper half of the keys, the smallest first; equal ones stay in their order.
void sort(std::span<u64> keys, u64* spare)
{
    if (keys.size() < 48)
    {
        for (size_t i = 1; i < keys.size(); ++i)
        {
            const u64 key = keys[i];
            size_t at = i;
            for (; at && keys[at - 1] >> 32 > key >> 32; --at)
                keys[at] = keys[at - 1];
            keys[at] = key;
        }
        return;
    }
    constexpr u32 bits = 11, rooms = 1u << bits;
    u64* from = keys.data();
    for (const u32 shift : {32u, 32u + bits, 32u + bits * 2})
    {
        u32 begins[rooms]{};
        for (size_t i = 0; i < keys.size(); ++i)
            ++begins[from[i] >> shift & (rooms - 1)];
        for (u32 room = 0, sum = 0; room < rooms; ++room)
            sum += std::exchange(begins[room], sum);
        for (size_t i = 0; i < keys.size(); ++i)
            spare[begins[from[i] >> shift & (rooms - 1)]++] = from[i];
        std::swap(from, spare);
    }
    if (from != keys.data())
        std::memcpy(keys.data(), from, keys.size_bytes());
}

// The points of a renderer in the order of their ribbons, and the pieces between them: more where a ribbon bends in the
// picture, none where it is behind the camera.
void lay_ribbons(std::span<Record> points, std::vector<RibbonQuad>& quads, const Viewer& viewer, const u32 first, const RibbonShape& shape)
{
    const ScratchScope scratch;
    const size_t count = points.size();
    ScratchVector<u64> keys(scratch, count);
    for (size_t i = 0; i < count; ++i)
    {
        const u32 order = points[i].cells[ribbon_order];
        // Numbers below zero come first.
        keys.push_back(u64(order & 0x80000000u ? ~order : order | 0x80000000u) << 32 | i);
    }
    u64* const spare = static_cast<u64*>(scratch.take(count * sizeof(u64), 64));
    sort({&keys[0], count}, spare);
    for (size_t i = 0; i < count; ++i)
    {
        const u32 at = u32(keys[i]);
        keys[i] = u64(points[at].cells[ribbon_name]) << 32 | at;
    }
    sort({&keys[0], count}, spare);
    ScratchVector<Record> sorted(scratch, count);
    for (size_t i = 0; i < count; ++i)
        sorted.push_back(points[u32(keys[i])]);
    std::memcpy(points.data(), &sorted[0], points.size_bytes());

    const auto& [steps_asked, turns, tube, mapped, tiles] = shape;
    for (size_t begin = 0, end; begin < count; begin = end)
    {
        const u32 name = points[begin].cells[ribbon_name];
        for (end = begin + 1; end < count && points[end].cells[ribbon_name] == name; ++end)
            ;
        if (mapped != RibbonShape::Mapped::Given)
        {
            float length = 0;
            Fvector last = points[begin].place();
            for (size_t i = begin; i < end; ++i)
            {
                const Fvector here = points[i].place();
                length += here.distance_to(last);
                last = here;
                points[i].cells[ribbon_along] = std::bit_cast<u32>(length);
            }
            const float scale = mapped == RibbonShape::Mapped::Whole ? tiles / std::max(length, 1e-6f) : tiles;
            for (size_t i = begin; i < end; ++i)
                points[i].cells[ribbon_along] = std::bit_cast<u32>(points[i].number(ribbon_along) * scale);
        }
        for (size_t i = begin; i + 1 < end; ++i)
        {
            const Fvector a = points[i].place(), b = points[i + 1].place();
            const Fvector way = Fvector().sub(b, a);
            const float length = way.magnitude();
            if (length < 1e-6f)
                continue;
            const float depth = std::max(viewer.forward.dotproduct(Fvector().sub(a, viewer.position)), viewer.forward.dotproduct(Fvector().sub(b, viewer.position)));
            if (depth <= 0 && viewer.sides_count)
                continue;
            u32 steps = std::max(steps_asked, 1u);
            if (!steps_asked)
            {
                const auto bend = [&](const size_t from, const size_t to) {
                    const Fvector other = Fvector().sub(points[to].place(), points[from].place());
                    const float size = other.magnitude() * length;
                    return size > 1e-12f ? std::acos(std::clamp(way.dotproduct(other) / size, -1.f, 1.f)) : 0.f;
                };
                const float angle = std::max(i > begin ? bend(i - 1, i) : 0.f, i + 2 < end ? bend(i + 1, i + 2) : 0.f);
                // As many that none departs from the curve by more than about two pixels of a thousand.
                const float seen = length * viewer.size_at_one / std::max(depth, 0.1f);
                steps = std::clamp(u32(std::ceil(std::sqrt(angle * seen * 60.f))), 1u, RibbonShape::most_steps);
            }
            for (u32 step = 0; step < steps; ++step)
                for (u32 turn = 0; turn < turns; ++turn)
                    quads.push_back({first + u32(i), step, steps, i == begin, i + 2 == end, turn, turns, tube});
        }
    }
}
} // namespace

RibbonShape::RibbonShape(const Settings& settings)
{
    // One strip, several that go through the middle, or a tube.
    const std::string_view shape = settings.text("shape", "plane"), over = settings.text("mapped", "whole");
    tube = shape == "tube";
    steps = u32(std::clamp(settings.number("steps", 0), 0.f, float(most_steps)));
    turns = shape == "plane" ? 1 : u32(std::clamp(settings.number("turns", tube ? 8.f : 2.f), tube ? 3.f : 1.f, 31.f));
    mapped = over == "whole" ? Mapped::Whole : over == "given" ? Mapped::Given : Mapped::Metre;
    tiles = settings.number("tiles", 1);
}

std::span<const Cell> cells_of(const Shown shown)
{
    switch (shown)
    {
    case Shown::Sprites: return sprite_cells;
    case Shown::Ribbon: return ribbon_cells;
    case Shown::Mesh: return mesh_cells;
    case Shown::Light: return light_cells;
    case Shown::Decal: return decal_cells;
    case Shown::Volume: return volume_cells;
    case Shown::Field: return field_cells;
    case Shown::Sheet: return sheet_cells;
    }
    return {};
}

namespace
{
GridBox box_of(const Emitter& emitter, const Instance& it)
{
    const auto& extent = emitter.grid->extent;
    const Fvector half{extent[0] * 0.5f, extent[1] * 0.5f, extent[2] * 0.5f};
    GridBox made{{}, {extent[0], 0, 0}, {0, extent[1], 0}, {0, 0, extent[2]}};
    if (!emitter.local)
    {
        made.corner.sub(it.place.position, half);
        return made;
    }
    made.corner = it.place.point(Fvector().mul(half, -1));
    for (Fvector* const edge : {&made.x, &made.y, &made.z})
        *edge = it.place.way(Fvector().mul(*edge, it.place.scale));
    return made;
}
} // namespace

void Show::list(Player& player, const Viewer& viewer)
{
    for (u32 kind = 0; kind < kinds; ++kind)
        m_items[kind].clear(), m_drawn[kind].clear();
    m_card_items.clear();
    std::array<u32, kinds> records{};
    player.m_numbers.camera_position = viewer.position;
    player.m_numbers.camera_forward = viewer.forward;
    player.m_numbers.camera_up = viewer.up;
    player.m_numbers.camera_right = viewer.right;
    for (const auto& troupe : player.m_troupes)
    {
        if (!troupe->playing)
            continue;
        for (u32 fold = 0; fold < troupe->folds.size(); ++fold)
        {
            bool in_sight = false;
            for (u32 lanes = troupe->folds[fold].living; lanes; lanes &= lanes - 1)
            {
                const u32 lane = u32(std::countr_zero(lanes)), instance = fold * instance_lanes + lane;
                Instance& it = troupe->instances[instance];
                if (!it.living || it.hidden || it.asleep)
                    continue;
                const bool seen = it.in_hand || viewer.sees(it.bounds);
                if (!seen && !std::ranges::any_of(troupe->parts, &Troupe::Part::draws_unseen))
                    continue;
                in_sight = true;
                it.between = troupe->limits.tick > 0 ? std::min(it.waiting / troupe->limits.tick, 1.f) : 1.f;
                const Fvector center = Fvector().add(it.bounds.least, it.bounds.greatest).mul(0.5f);
                const float distance = viewer.position.distance_to(center);
                const float share = it.in_hand ? 1.f : viewer.share_at(distance), of_volume = viewer.share_at(distance, Viewer::volume_reach);
                for (u32 part = 0; part < troupe->parts.size(); ++part)
                {
                    const Troupe::Part& of = troupe->parts[part];
                    const Crowd& crowd = troupe->crowd(instance, part);
                    const u32 living = crowd.card ? crowd.card->high * page_lanes : crowd.living;
                    if (!living)
                        continue;
                    const bool part_seen = seen && (it.in_hand || viewer.sees(crowd.bounds));
                    for (u32 show = 0; show < of.shows.size(); ++show)
                    {
                        // Of a crowd each page is looked at by itself (fill).
                        const bool in_reach = crowd.herd || (distance >= of.shows[show].near_end && distance <= of.shows[show].far_end);
                        if (!in_reach || (!part_seen && !of.shows[show].unseen))
                            continue;
                        const Renderer& renderer = of.emitter->renderers[show];
                        const float fade = crowd.herd ? 1.f : renderer.shown == Shown::Volume ? of_volume : share;
                        if (fade <= 0 && !of.shows[show].unseen)
                            continue;
                        const u32 kind = u32(renderer.shown);
                        const bool of_cells = is_of_cells(renderer.shown);
                        const Item item{troupe.get(), instance, part, show, crowd.card ? 0 : of_cells ? living * u32(cells_of(renderer.shown).size()) / u32(cells_in_record) : living};
                        if (crowd.card)
                            m_card_items.push_back({item, renderer.shown, u32(m_drawn[kind].size())});
                        m_items[kind].push_back(item);
                        m_drawn[kind].push_back({troupe->effect.get(), of.emitter, &renderer, {it.handle, player.m_slots[it.handle].generation},
                            records[kind], 0, crowd.bounds, distance, fade, it.in_hand});
                        records[kind] += item.room;
                        if (of_cells)
                            m_drawn[kind].back().box = box_of(*of.emitter, it);
                    }
                }
            }
            if (!in_sight)
                continue;
            float* const numbers = troupe->folds[fold].numbers.get();
            for (const Troupe::Telling& telling : troupe->tellings)
            {
                float* const to = numbers + telling.slot * instance_lanes;
                if (telling.of == Troupe::Telling::Of::Tick)
                    for (u32 i = 0; i < telling.width; ++i)
                        std::fill_n(to + i * instance_lanes, instance_lanes, reinterpret_cast<const float*>(&player.m_numbers)[telling.from + i]);
                else if (telling.of == Troupe::Telling::Of::Instance && telling.from == offsetof(InstanceNumbers, between) / sizeof(float))
                    for (u32 lane = 0; lane < instance_lanes; ++lane)
                        to[lane] = troupe->instances[fold * instance_lanes + lane].between;
            }
        }
    }
    for (u32 kind = 0; kind < kinds; ++kind)
        if (m_records[kind].size() < records[kind])
            m_records[kind].resize(std::bit_ceil(records[kind]));
}

// What the video card is to make records of.
void Show::look(const Player& player, const Viewer& viewer)
{
    m_sight.clear();
    if (m_card_items.empty())
        return;
    const auto put = [&](const auto& record) {
        const size_t at = m_sight.words.size();
        m_sight.words.resize(at + sizeof(record) / sizeof(u32));
        std::memcpy(m_sight.words.data() + at, &record, sizeof(record));
        return u32(at);
    };
    card::View seen{}, in_hand{};
    for (u32 side = 0; side < viewer.sides_count; ++side)
        std::memcpy(seen.sides[side], &viewer.sides[side], sizeof(seen.sides[side]));
    const Fvector4 way{viewer.forward.x, viewer.forward.y, viewer.forward.z, -viewer.forward.dotproduct(viewer.position)};
    std::memcpy(seen.way, &way, sizeof(way));
    std::memcpy(in_hand.way, &way, sizeof(way));
    const u32 view = put(seen), view_in_hand = put(in_hand);

    const Troupe* troupe = nullptr;
    u32 instance = 0, numbers = 0;
    for (const CardItem& item : m_card_items)
    {
        Troupe& of = *item.of.troupe;
        if (troupe != &of || instance != item.of.instance)
        {
            troupe = &of;
            instance = item.of.instance;
            numbers = u32(m_sight.words.size());
            const float* const from = of.numbers(instance);
            for (u32 slot = 0; slot < of.effect->instance.slots; ++slot)
                put(from[slot * instance_lanes]);
            if (of.effect->body_points)
                card::put_surface(m_sight.words, of.instances[instance].holder(), of.effect->body_points);
            for (u32 part = 0; part < of.parts.size() && of.effect->has_grids; ++part)
            {
                const auto& grid = of.crowd(instance, part).card;
                const bool is_there = of.parts[part].emitter->grid && grid && grid->high;
                put(is_there ? card::GridRow{grid->pieces[0].ground, grid->turned} : card::GridRow{no_slot, 0});
            }
        }
        Drawn& drawn = m_drawn[u32(item.shown)][item.drawn];
        drawn.drawing = u32(m_sight.drawings.size());
        player.m_keeper.look(m_sight, *of.crowd(instance, item.of.part).card, *drawn.emitter->card, item.of.show, card::is_sorted(*drawn.renderer),
            numbers, item.drawn, drawn.in_hand ? view_in_hand : view);
    }
    card::Keeper::finish(m_sight);
}

void Show::fill(const Player& player, const Viewer& viewer, const Shown shown, const u32 number)
{
    const Item& item = m_items[u32(shown)][number];
    if (m_drawn[u32(shown)][number].drawing != no_slot)
        return;
    Drawn& drawn = m_drawn[u32(shown)][number];
    Troupe& troupe = *item.troupe;
    const Troupe::Part& part = troupe.parts[item.part];
    const Troupe::Part::Showing& showing = part.shows[item.show];
    const Crowd& crowd = troupe.crowd(item.instance, item.part);
    const Cell* const cells = cells_of(shown).data();
    const bool by_depth = showing.by_depth && (shown == Shown::Sprites || shown == Shown::Mesh);

    const Holder holder = troupe.instances[item.instance].holder();
    const std::vector<Cells> grids = troupe.grids(item.instance);
    const auto run = [&](const Page& page, float* const columns) {
        return showing.act.runner->run({.attributes = page.numbers.get(), .instance = troupe.numbers(item.instance), .constants = showing.act.constants,
            .tables = tables::begin(), .results = columns, .world = player.m_world, .holder = &holder, .grids = grids.empty() ? nullptr : grids.data(), .lanes = page.lanes});
    };
    if (is_of_cells(shown))
    {
        const size_t words = cells_of(shown).size();
        u32* const to = m_records[u32(shown)][drawn.first].cells.data();
        xr_parallel_for("Effects: cells", TaskRange<u32>(0, crowd.pages.size(), 32), [&](const TaskRange<u32>& range) {
            const ScratchScope scratch;
            float* const columns = static_cast<float*>(scratch.take(size_t(drawn.renderer->record.slots) * page_lanes * sizeof(float), 64));
            for (u32 page = range.begin(); page < range.end(); ++page)
            {
                const u64 seen = run(crowd.pages[page], columns);
                u32* const own = to + page * page_lanes * words;
                simd::effects_columns->pack(columns, page_lanes, page_lanes, cells, words, number, own);
                for (u64 unseen = ~seen; unseen; unseen &= unseen - 1)
                    std::fill_n(own + size_t(std::countr_zero(unseen)) * words, words, 0u);
            }
        });
        drawn.count = item.room;
        return;
    }

    const ScratchScope scratch;
    float* const columns = static_cast<float*>(scratch.take(size_t(drawn.renderer->record.slots) * part.lanes * sizeof(float), 64));
    // Seven more than there are: the kernel fills whole registers.
    Record* const made = static_cast<Record*>(scratch.take((size_t(item.room) + page_lanes) * sizeof(Record), 64));
    ScratchVector<u64> keys(scratch, by_depth ? item.room : 0);
    const float way[]{viewer.forward.x, viewer.forward.y, viewer.forward.z, -viewer.forward.dotproduct(viewer.position)};

    u32 count = 0;
    for (u32 i = 0; i < crowd.pages.size(); ++i)
    {
        const Page& page = crowd.pages[i];
        if (crowd.herd && i < crowd.herd->looks.size())
        {
            Box box = crowd.herd->looks[i].box;
            const float distance = box.distance_to(viewer.position), reach = crowd.herd->reach;
            box.least.sub(Fvector{reach, reach, reach});
            box.greatest.add(Fvector{reach, reach, reach});
            if (distance < showing.near_end || distance >= showing.far_end || (viewer.farthest > 0 && distance > viewer.farthest) ||
                (!showing.unseen && !drawn.in_hand && !viewer.sees(box)))
                continue;
        }
        const u64 seen = run(page, columns);
        if (!seen)
            continue;
        simd::effects_columns->pack(columns, part.lanes, page.lanes, cells, cells_in_record, number, made[count].cells.data());
        std::array<u32, page_lanes + 8> depths;
        if (by_depth)
            simd::effects_columns->depths(columns, columns + part.lanes, columns + part.lanes * 2, page.lanes, way, depths.data());
        // What is not seen is left out.
        u32 kept = count;
        for (u32 lane = 0; lane < page.lanes; ++lane)
            if (seen >> lane & 1)
            {
                if (kept != count + lane)
                    made[kept] = made[count + lane];
                if (by_depth)
                    keys.push_back(u64(depths[lane]) << 32 | kept);
                ++kept;
            }
        count = kept;
    }

    Record* const to = m_records[u32(shown)].data() + drawn.first;
    if (by_depth && count > 1)
    {
        sort({&keys[0], count}, static_cast<u64*>(scratch.take(count * sizeof(u64), 64)));
        for (u32 i = 0; i < count; ++i)
            to[i] = made[u32(keys[i])];
    }
    else
        std::memcpy(to, made, count * sizeof(Record));
    drawn.count = count;
    if (shown == Shown::Ribbon)
    {
        m_quads_of[number].clear();
        if (count > 1)
            lay_ribbons({to, count}, m_quads_of[number], viewer, drawn.first, RibbonShape(drawn.renderer->settings));
    }
}

void Show::make(Player& player, const Viewer& viewer)
{
    const auto began = std::chrono::steady_clock::now();
    m_eye = viewer.position;
    m_forward = viewer.forward;
    m_size_at_one = viewer.size_at_one;
    list(player, viewer);
    look(player, viewer);
    m_quads_of.resize(std::max(m_quads_of.size(), m_items[u32(Shown::Ribbon)].size()));

    struct Task
    {
        Shown shown;
        u32 begin, end;
    };
    std::vector<Task> tasks;
    for (u32 kind = 0; kind < kinds; ++kind)
        for (u32 i = 0, begin = 0, cost = 0; i < m_items[kind].size(); ++i)
        {
            cost += m_items[kind][i].room + 8;
            if (cost < 512 && i + 1 < m_items[kind].size())
                continue;
            tasks.push_back({Shown(kind), begin, i + 1});
            begin = i + 1;
            cost = 0;
        }
    xr_parallel_for("Effects: records", TaskRange<size_t>(0, tasks.size(), 1), [&](const TaskRange<size_t>& range) {
        for (size_t task = range.begin(); task < range.end(); ++task)
            for (u32 i = tasks[task].begin; i < tasks[task].end; ++i)
                fill(player, viewer, tasks[task].shown, i);
    });

    m_quads.clear();
    auto& ribbons = m_drawn[u32(Shown::Ribbon)];
    for (u32 i = 0; i < ribbons.size(); ++i)
    {
        ribbons[i].first = u32(m_quads.size());
        ribbons[i].count = u32(m_quads_of[i].size());
        m_quads.insert(m_quads.end(), m_quads_of[i].begin(), m_quads_of[i].end());
    }
    m_milliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
}
} // namespace effects
