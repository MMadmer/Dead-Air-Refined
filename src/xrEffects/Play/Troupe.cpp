// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Troupe.h"
#include "Pace.h"

#include "xrEffects/Effect/Silent.h"

#include <algorithm>
#include <bit>

namespace effects
{
namespace
{
struct Source
{
    std::string_view name;
    Troupe::Telling::Of of;
    u32 from;
};
using Of = Troupe::Telling::Of;
#define OF_TICK(name) {"engine." #name, Of::Tick, offsetof(TickNumbers, name) / sizeof(float)}
#define OF_INSTANCE(name, field) {"engine." name, Of::Instance, offsetof(InstanceNumbers, field) / sizeof(float)}
constexpr Source sources[]{
    OF_TICK(time),
    OF_TICK(camera_position),
    OF_TICK(camera_forward),
    OF_TICK(camera_up),
    OF_TICK(camera_right),
    OF_TICK(wind),
    OF_TICK(open_wind),
    OF_TICK(gusts),
    OF_TICK(quality),
    OF_INSTANCE("dt", dt),
    OF_INSTANCE("tick", tick),
    OF_INSTANCE("position", position),
    OF_INSTANCE("previous_position", previous_position),
    OF_INSTANCE("velocity", velocity),
    OF_INSTANCE("rotation", rotation),
    OF_INSTANCE("scale", scale),
    OF_INSTANCE("camera_distance", camera_distance),
    OF_INSTANCE("unseen_time", unseen_time),
    OF_INSTANCE("seed", seed),
    OF_INSTANCE("between", between),
    OF_INSTANCE("stopping", stopping),
    OF_INSTANCE("middle", middle),
    OF_INSTANCE("radius", radius),
    {"emitter.count", Of::Count, 0},
    {"emitter.spawn_scale", Of::SpawnScale, 0},
    {"engine.exposure", Of::Exposure, 0},
};
#undef OF_TICK
#undef OF_INSTANCE

// A page is as long as the emitter can fill it: a small effect stays within a few lines of the cache.
u32 lanes_of_page(const u32 most)
{
    return most >= page_lanes ? page_lanes : std::max(8u, std::bit_ceil(most));
}

Reaction reaction_of(const std::string_view name, const Reaction otherwise)
{
    return name == "stop" ? Reaction::Stop : name == "remove" ? Reaction::Remove : name == "sleep" ? Reaction::Rest : otherwise;
}
} // namespace

Numbers make_numbers(const size_t count) { return Numbers(static_cast<float*>(::operator new(count * sizeof(float), std::align_val_t(64)))); }

void Pages::add(const u32 numbers)
{
    if (m_count)
        m_others.push_back({make_numbers(numbers), 0});
    else if (!m_first.numbers)
        m_first.numbers = make_numbers(numbers);
    ++m_count;
}

void Pages::add(float* const numbers)
{
    Page& page = m_count ? m_others.emplace_back() : m_first;
    page.numbers = Numbers(numbers, FreeNumbers{true});
    ++m_count;
}

void Pages::drop_last()
{
    if (--m_count)
        m_others.pop_back();
    else
        m_first.lanes = 0;
}

void Pages::clear()
{
    m_others.clear();
    m_first.lanes = 0;
    m_count = 0;
}

GridBox box_of(const Emitter& emitter, const Instance& it)
{
    const auto& [x, y, z] = emitter.grid->extent;
    const auto& at = emitter.grid->middle;
    GridBox made{{at[0] - x * 0.5f, at[1] - y * 0.5f, at[2] - z * 0.5f}, {x, 0, 0}, {0, y, 0}, {0, 0, z}};
    if (!emitter.local)
    {
        made.corner.add(it.place.position);
        return made;
    }
    made.corner = it.place.point(made.corner);
    for (Fvector* const edge : {&made.x, &made.y, &made.z})
        *edge = it.place.way(Fvector().mul(*edge, it.place.scale));
    return made;
}

void find_solid(const World& world, const Emitter& emitter, const Instance& it, const std::span<u32> bits)
{
    const Grid& grid = *emitter.grid;
    const auto& cells = grid.cells;
    GridBox box = box_of(emitter, it);
    Fmatrix place;
    place.identity();
    place.i.mul(box.x, 1 / float(cells[0]));
    place.j.mul(box.y, 1 / float(cells[1]));
    place.k.mul(box.z, 1 / float(cells[2]));
    place.c = box.corner;
    const u32 words = (cells[0] + 31) / 32;
    std::vector<u32> rows(size_t(words) * cells[1] * cells[2]);
    world.find_solid(place, cells, rows);
    for (u32 z = 0; z < cells[2]; ++z)
        for (u32 y = 0; y < cells[1]; ++y)
            for (u32 i = 0; i < words; ++i)
                for (u32 row = rows[(size_t(z) * cells[1] + y) * words + i]; row; row &= row - 1)
                {
                    const u32 x = i * 32 + u32(std::countr_zero(row));
                    const u32 page = grid.page_part(0, x) + grid.page_part(1, y) + grid.page_part(2, z);
                    const u32 lane = grid.lane_part(0, x) + grid.lane_part(1, y) + grid.lane_part(2, z);
                    bits[page * 2 + lane / 32] |= 1u << lane % 32;
                }
}

Act::Act(const Program& program, const u32 lanes)
    : runner(Runner::of(program, lanes)), constants(reinterpret_cast<const float*>(program.constants.data()))
{}

Births::Births(const Layout& particle, const Layout& born) : slots(particle.slots + born.slots)
{
    const auto slot = [&](const std::string_view name) {
        const Layout::Entry* const entry = born.find(name);
        return entry ? particle.slots + entry->slot : no_slot;
    };
    fraction = slot("spawn.fraction");
    dt = slot("spawn.dt");
    id = slot("spawn.id");
    index = slot("spawn.index");
    count = slot("spawn.count");
    group = slot("spawn.group");
    in_level = slot("spawn.in_level");
}

Troupe::Troupe(std::shared_ptr<const Effect> effect_, const u32 quality) : effect(std::move(effect_))
{
    if (!effect->start.empty())
        start = Act(effect->start, instance_lanes);
    if (!effect->update.empty())
        update = Act(effect->update, instance_lanes);
    for (const Emitter& emitter : effect->emitters)
    {
        Part& part = parts.emplace_back();
        part.emitter = &emitter;
        part.lanes = emitter.grid ? page_lanes : lanes_of_page(emitter.most);
        part.numbers = std::max(emitter.particle.slots + (emitter.grid ? u32(emitter.grid->doubled.size()) : 0u), 1u) * part.lanes;
        part.reach = emitter.settings.number("bounds", -1);
        // Ribbons go from one particle to the next as they lie.
        const bool in_order = std::ranges::contains(emitter.renderers, Shown::Ribbon, &Renderer::shown);
        const auto by_place = [](const Stage& stage) { return stage.meets == Stage::Meets::Near && stage.within > 0; };
        const bool is_met = std::ranges::any_of(effect->emitters, [&](const Emitter& other) {
            return std::ranges::any_of(other.stages, [&](const Stage& stage) { return by_place(stage) && &effect->emitters[stage.of] == &emitter; });
        });
        part.is_herd = !emitter.card && emitter.place[0].slot != no_slot && (emitter.levels.count > 1 ||
            (!in_order && (is_met || std::ranges::any_of(emitter.stages, by_place))));
        part.tells = !emitter.card && (!emitter.events.empty() ||
            !effect->sounds.empty() || std::ranges::any_of(effect->children, [](const Effect::Child& child) { return !child.name.empty(); }));
        for (const Event& event : emitter.events)
            part.channels.push_back(event.of_world ? 0 : no_slot);
        for (const Renderer& renderer : emitter.renderers)
        {
            const float far_end = renderer.settings.number("far", 0);
            // Liquids cast nothing.
            const bool shades = renderer.shown == Shown::Volume && renderer.settings.number("surface", 0) <= 0;
            part.shows.push_back({emitter.card ? Act() : Act(renderer.program, part.lanes), renderer.settings.text("sort", "depth") != "none",
                renderer.settings.number("near", 0), far_end > 0 ? far_end : flt_max, renderer.settings.truth("unseen", false), shades});
            part.draws_unseen |= part.shows.back().unseen;
            casts |= shades;
        }
        for (const Handler& handler : emitter.handlers)
        {
            Part::Heard& heard = part.heard.emplace_back();
            if (handler.emitter != no_slot)
            {
                const auto& events = effect->emitters[handler.emitter].events;
                heard.event = u32(std::ranges::find(events, handler.event, &Event::name) - events.begin());
            }
            if (emitter.card)
                continue;
            heard.spawn = Act(handler.spawn, part.lanes);
            heard.births = Births(emitter.particle, handler.born);
        }
        if (emitter.card)
            continue;
        part.spawn = Act(emitter.spawn, part.lanes);
        part.births = Births(emitter.particle, emitter.born);
        if (!emitter.update.empty())
            part.update = Act(emitter.update, part.lanes);
        for (const Stage& stage : emitter.stages)
        {
            part.stages.push_back(Act(stage.program, part.lanes));
            part.stages_change_others.push_back(stage.of == parts.size() - 1 && std::ranges::any_of(stage.program->writes, [&](const Recipe::Write& write) {
                return std::ranges::contains(emitter.place, write.slot, &Kept::slot) ||
                    std::ranges::any_of(stage.others, [&](const Stage::Told& told) { return write.slot - told.from < told.width; });
            }));
        }
    }
    find_order();
    const auto names = standard_names();
    for (const Effect::Told& told : effect->told)
    {
        const Standard& name = names[told.what];
        const auto source = std::ranges::find(sources, name.name, &Source::name);
        R_ASSERT2(source != std::end(sources), "The engine does not tell effects a number they know");
        tellings.push_back({told.slot, source->from, name.type.width, told.emitter, source->of});
    }
    set_quality(quality);
}

void Troupe::set_quality(const u32 quality)
{
    const auto number = [&](const std::string_view name, const float otherwise) {
        return effect->settings.number_at(name, effect->kind_settings.number_at(name, otherwise, quality), quality);
    };
    const auto text = [&](const std::string_view name) { return effect->settings.text(name, effect->kind_settings.text(name)); };
    for (Part& part : parts)
        part.active = quality >= u32(part.emitter->settings.number("quality", 0));
    limits.distance = number("distance", 0);
    limits.fade = number("fade", limits.distance * g_silent_effect->fade);
    limits.tick = number("tick", 0);
    limits.margin = number("margin", 0);
    limits.weight = number("budget", 1);
    limits.most = u32(std::max(number("most", 0), 0.f));
    limits.unseen = number("unseen", g_silent_effect->unseen);
    limits.lod = number("lod", 1) != 0;
    limits.oldest_yields = text("yields") == "oldest";
    limits.lasts = 0;
    for (const Emitter& emitter : effect->emitters)
        limits.lasts = std::max(limits.lasts, emitter.settings.number("lasts", 0));
    limits.warm = number("warm", 0);
    limits.warm_tick = std::max(number("warm_tick", 1 / g_silent_effect->warm_rate), 1 / g_effect_pace->warm_rate_most);
    limits.culled = reaction_of(text("culled"), Reaction::Stop);
    limits.sleeps_unseen = !text("hidden").empty() && text("hidden") != "play";
    limits.hidden = reaction_of(text("hidden"), Reaction::Rest);
    // What the world tells is heard for one frame: who listens to it does not miss any. The pages of a crowd skip frames by
    // themselves.
    if (std::ranges::any_of(effect->emitters, [](const Emitter& e) {
            return e.levels.count > 1 || std::ranges::any_of(e.handlers, [](const Handler& h) { return h.emitter == no_slot; });
        }))
    {
        limits.lod = false;
        limits.tick = 0;
    }
}

u32 Troupe::enter()
{
    auto fold = std::ranges::find_if(folds, [](const Fold& f) { return f.living != 0xff; });
    if (fold == folds.end())
    {
        const size_t count = std::max(effect->instance.slots, 1u) * size_t(instance_lanes);
        folds.push_back({make_numbers(count), 0});
        std::memset(folds.back().numbers.get(), 0, count * sizeof(float));
        instances.resize(folds.size() * instance_lanes);
        crowds.resize(instances.size() * parts.size());
        fold = folds.end() - 1;
    }
    const u32 lane = u32(std::countr_one(fold->living));
    fold->living |= u8(1u << lane);
    const u32 instance = u32(fold - folds.begin()) * instance_lanes + lane;
    instances[instance] = {};
    float* const own = numbers(instance);
    for (u32 slot = 0; slot < effect->instance.slots; ++slot)
        own[slot * instance_lanes] = 0;
    for (const User& user : effect->users)
        if (user.slot != no_slot)
            for (u32 i = 0; i < user.type.width; ++i)
                own[(user.slot + i) * instance_lanes] = user.value[i];
    ++playing;
    return instance;
}

void Troupe::leave(const u32 instance)
{
    folds[instance / instance_lanes].living &= u8(~(1u << instance % instance_lanes));
    for (u32 part = 0; part < parts.size(); ++part)
        crowd(instance, part) = {};
    --playing;
}

void Troupe::find_order()
{
    std::vector<bool> stands(parts.size());
    const auto waits = [&](const u32 number) {
        return std::ranges::any_of(parts[number].emitter->handlers, [&](const Handler& handler) {
            return handler.emitter != no_slot && handler.emitter != number && !stands[handler.emitter];
        });
    };
    while (order.size() < parts.size())
    {
        u32 first = no_slot, next = no_slot;
        for (u32 number = 0; number < parts.size() && next == no_slot; ++number)
            if (!stands[number])
            {
                first = std::min(first, number);
                if (!waits(number))
                    next = number;
            }
        // Of those who hear one another the first one written begins.
        if (next == no_slot)
            next = first;
        Part& part = parts[next];
        for (u32 i = 0; i < part.heard.size(); ++i)
            if (const u32 source = part.emitter->handlers[i].emitter; source != no_slot && source != next)
                part.heard[i].is_late = !stands[source];
        stands[next] = true;
        order.push_back(next);
    }
    for (Part& part : parts)
        part.first_handler = std::exchange(handlers, handlers + u32(part.heard.size()));
}

bool Troupe::is_over(const u32 instance) const
{
    const Instance& it = instances[instance];
    if (it.stopping || whole(instance, effect->state))
        return true;
    if (effect->has_grids && std::ranges::all_of(effect->emitters, [](const Emitter& emitter) { return emitter.grid.has_value(); }))
        return false;
    return std::ranges::all_of(effect->emitters, [&](const Emitter& emitter) {
        // One that only answers events ends with those it listens to; the world never ends.
        return whole(instance, emitter.state) ||
            (emitter.spawners.empty() && std::ranges::none_of(emitter.handlers, [](const Handler& h) { return h.emitter == no_slot; }));
    });
}

bool Troupe::is_empty(const u32 instance) const
{
    const Instance& it = instances[instance];
    return !it.awaits && (effect->has_grids ? it.empty > limits.lasts : !it.living);
}

std::vector<Cells> Troupe::grids(const u32 instance) const
{
    std::vector<Cells> made(effect->has_grids ? parts.size() : 0);
    for (size_t part = 0; part < made.size(); ++part)
        if (const auto& cells = crowds[instance * parts.size() + part].cells)
        {
            const Grid& grid = *parts[part].emitter->grid;
            Cells& own = made[part] = {&grid, cells->ground.get(), parts[part].numbers, cells->columns.data()};
            for (u32 axis = 0; axis < 3; ++axis)
                own.at.axes[axis] = {s32(grid.cells[axis]), s32(grid.shift[axis]), s32(grid.page_part(axis, 1u << grid.shift[axis]) * own.page),
                    std::countr_zero(std::max(grid.lane_part(axis, 1), 1u))};
        }
    return made;
}
} // namespace effects
