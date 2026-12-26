// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Player.h"
#include "Columns.h"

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
constexpr float longest_tick = 0.1f; // seconds: a longer wait is lived through in several
constexpr u32 most_ticks = 4;        // of one instance in a frame
constexpr u32 most_instances = 16384;
constexpr u32 job_cost = 4096;       // lanes times steps of work that is worth a task of its own
constexpr u32 shared_pages = 4;      // of one emitter that a task takes

u32 scatter(u32 bits)
{
    bits = (bits ^ bits >> 16) * 0x7feb352du;
    bits = (bits ^ bits >> 15) * 0x846ca68bu;
    return bits ^ bits >> 16;
}
float unit(const u32 bits) { return float(bits >> 8) * (1.f / 16777216.f); }

// The last living lanes go into the places of the dead ones.
u32 close_ranks(const Page& page, const u32 slots, const u32 stride, const u64 living)
{
    const u32 count = u32(std::popcount(living));
    const u64 front = count >= 64 ? ~0ull : (1ull << count) - 1;
    u8 to[64], from[64];
    u32 moves = 0;
    for (u64 holes = ~living & front, others = living & ~front; holes; holes &= holes - 1, others &= others - 1)
    {
        to[moves] = u8(std::countr_zero(holes));
        from[moves++] = u8(std::countr_zero(others));
    }
    float* column = page.numbers.get();
    if (moves)
        for (u32 slot = 0; slot < slots; ++slot, column += stride)
            for (u32 i = 0; i < moves; ++i)
                column[to[i]] = column[from[i]];
    return count;
}

// Lanes of one page to the end of another, which has room for them.
void append(Page& to, const float* const numbers, const u32 first, const u32 count, const u32 slots, const u32 stride)
{
    for (u32 slot = 0; slot < slots; ++slot)
        std::memcpy(to.numbers.get() + slot * stride + to.lanes, numbers + slot * stride + first, count * sizeof(float));
    to.lanes += count;
}

// All pages but the last are full again.
void fill_pages(Crowd& crowd, const Troupe::Part& part)
{
    Pages& pages = crowd.pages;
    const u32 slots = part.emitter->particle.slots;
    for (u32 i = 0; i + 1 < pages.size(); ++i)
        while (pages[i].lanes < part.lanes && i + 1 < pages.size())
        {
            Page& last = pages.last();
            const u32 count = std::min(part.lanes - pages[i].lanes, last.lanes);
            append(pages[i], last.numbers.get(), last.lanes - count, count, slots, part.lanes);
            last.lanes -= count;
            if (!last.lanes)
                pages.drop_last();
        }
    if (pages.size() && !pages.last().lanes)
        pages.drop_last();
}

// Particles of a scratch page that live join the others.
void join(Crowd& crowd, const Troupe::Part& part, const float* const numbers, const u32 lanes, u64 living)
{
    const u32 slots = part.emitter->particle.slots;
    while (living)
    {
        const u32 first = u32(std::countr_zero(living));
        u32 run = std::min(u32(std::countr_one(living >> first)), lanes - first);
        if (!crowd.pages.size() || crowd.pages.last().lanes == part.lanes)
            crowd.pages.add(part.numbers);
        Page& page = crowd.pages.last();
        run = std::min(run, part.lanes - page.lanes);
        append(page, numbers, first, run, slots, part.lanes);
        crowd.living += run;
        living &= run >= 64 ? 0 : ~(((1ull << run) - 1) << first);
    }
}

void fill(float* const column, const u32 lanes, const u32 bits)
{
    std::fill_n(reinterpret_cast<u32*>(column), lanes, bits);
}

void move_box(Box& box, const Placement& place)
{
    Fvector center = Fvector().add(box.least, box.greatest).mul(0.5f);
    const Fvector half = Fvector().sub(box.greatest, box.least).mul(0.5f);
    center = place.point(center);
    Fvector reach{0, 0, 0};
    for (u32 axis = 0; axis < 3; ++axis)
    {
        Fvector side{0, 0, 0};
        side[axis] = half[axis] * place.scale[axis];
        side = place.way(side);
        reach.add(Fvector{_abs(side.x), _abs(side.y), _abs(side.z)});
    }
    box.least.sub(center, reach);
    box.greatest.add(center, reach);
}
} // namespace

bool Viewer::sees(const Box& box) const
{
    if (box.is_empty())
        return false;
    for (u32 i = 0; i < sides_count; ++i)
    {
        const Fplane& side = sides[i];
        const Fvector farthest{side.n.x > 0 ? box.greatest.x : box.least.x, side.n.y > 0 ? box.greatest.y : box.least.y,
            side.n.z > 0 ? box.greatest.z : box.least.z};
        if (side.n.dotproduct(farthest) + side.d < 0)
            return false;
    }
    return true;
}

Player::Player(Find find, const World* const world) : m_find(std::move(find)), m_world(world) {}
Player::~Player() = default;

// ----------------------------------------------------------------------------------------------- What the game asks for

u32 Player::channel_named(const std::string_view name, const Layout& record)
{
    const auto known = std::ranges::find(m_channels, name, &Channel::name);
    if (known != m_channels.end())
        return u32(known - m_channels.begin());
    m_channels.push_back({std::string(name), record, {}, {}});
    m_channels.back().now.width = m_channels.back().next.width = record.slots;
    return u32(m_channels.size() - 1);
}

Troupe& Player::troupe_of(const std::shared_ptr<const Effect>& effect)
{
    if (const auto known = m_known.find(effect.get()); known != m_known.end())
        return *m_troupes[known->second];
    m_known.emplace(effect.get(), u32(m_troupes.size()));
    Troupe& troupe = *m_troupes.emplace_back(std::make_unique<Troupe>(effect, m_quality));
    if (!effect->kind.empty())
    {
        auto kind = std::ranges::find(m_kinds, effect->kind, &Family::name);
        if (kind == m_kinds.end())
            kind = m_kinds.insert(m_kinds.end(), {effect->kind, 0, u32(effect->kind_settings.number_at("most", 0, m_quality))});
        troupe.kind = u32(kind - m_kinds.begin());
    }
    for (Troupe::Part& part : troupe.parts)
    {
        const Emitter& emitter = *part.emitter;
        for (u32 i = 0; i < emitter.events.size(); ++i)
            if (emitter.events[i].of_world)
                part.channels[i] = channel_named(emitter.events[i].name, emitter.events[i].record);
        for (u32 i = 0; i < part.heard.size(); ++i)
            if (emitter.handlers[i].emitter == no_slot)
                part.heard[i].channel = channel_named(emitter.handlers[i].event, emitter.handlers[i].record);
    }
    // They are asked for by the first particle that plays one: the effect may be one of them itself.
    troupe.children.resize(effect->children.size());
    return troupe;
}

const Player::Slot* Player::find(const Handle handle) const
{
    if (handle.index >= m_slots.size())
        return nullptr;
    const Slot& slot = m_slots[handle.index];
    return slot.troupe && slot.generation == handle.generation ? &slot : nullptr;
}

Instance* Player::instance_of(const Handle handle)
{
    const Slot* const slot = find(handle);
    return slot ? &slot->troupe->instances[slot->instance] : nullptr;
}

// Whether there may be one more: if there are as many as may be, the farthest of them has to go.
bool Player::makes_room(Troupe& troupe, const Start& start)
{
    const Limits& limits = troupe.limits;
    const float distance = m_moment.viewer.position.distance_to(start.place.position);
    if (limits.distance > 0 && distance > limits.distance && limits.culled != Reaction::Rest)
        return false;
    const auto make = [&](const u32 playing, const u32 most, const auto& is_rival) {
        if (!most || playing < most || limits.culled == Reaction::Rest)
            return true;
        Troupe* whose = nullptr;
        u32 who = 0;
        float farthest = distance;
        for (const auto& other : m_troupes)
            if (is_rival(*other))
                for (u32 i = 0; i < other->instances.size(); ++i)
                {
                    const Instance& it = other->instances[i];
                    if ((other->folds[i / instance_lanes].living >> i % instance_lanes & 1) == 0 || it.stopping)
                        continue;
                    const float d = m_moment.viewer.position.distance_to(it.place.position);
                    if (d >= farthest)
                        farthest = d, whose = other.get(), who = i;
                }
        if (!whose)
            return false;
        if (whose->limits.culled == Reaction::Remove)
            leave(*whose, who);
        else
            whose->instances[who].stopping = true;
        return true;
    };
    if (!make(troupe.playing, limits.most, [&](const Troupe& other) { return &other == &troupe; }))
        return false;
    return troupe.kind == no_slot ||
        make(m_kinds[troupe.kind].playing, m_kinds[troupe.kind].most, [&](const Troupe& other) { return other.kind == troupe.kind; });
}

Handle Player::play(const std::string_view name, const Start& start)
{
    const auto effect = m_find(name);
    return effect ? play(effect, start) : Handle{};
}

Handle Player::play(const std::shared_ptr<const Effect>& effect, const Start& start)
{
    Troupe& troupe = troupe_of(effect);
    // Effects that play effects end somewhere.
    const bool too_many = m_slots.size() - m_free.size() >= most_instances;
    if (too_many || (!start.must_play && !makes_room(troupe, start)))
    {
        ++m_count.refused;
        return {};
    }
    const u32 instance = troupe.enter();
    if (troupe.kind != no_slot)
        ++m_kinds[troupe.kind].playing;
    if (m_free.empty())
    {
        m_free.push_back(u32(m_slots.size()));
        m_slots.emplace_back();
    }
    const u32 index = m_free.back();
    m_free.pop_back();
    Slot& slot = m_slots[index];
    slot = {&troupe, instance, slot.generation + 1};

    Instance& it = troupe.instances[instance];
    it.place = start.place;
    it.before = start.place.position;
    it.velocity = start.velocity;
    it.in_hand = start.in_hand;
    it.handle = index;
    m_seed = scatter(m_seed + 0x9e3779b9u);
    const float own = effect->settings.number("seed", 0);
    it.seed = start.seed ? start.seed : own != 0 ? u32(own) : m_seed;
    return {index, slot.generation};
}

void Player::leave(Troupe& troupe, const u32 instance)
{
    const u32 index = troupe.instances[instance].handle;
    troupe.leave(instance);
    if (troupe.kind != no_slot)
        --m_kinds[troupe.kind].playing;
    m_slots[index].troupe = nullptr;
    m_free.push_back(index);
}

void Player::stop(const Handle handle)
{
    if (Instance* const it = instance_of(handle))
        it->stopping = true;
}

void Player::remove(const Handle handle)
{
    if (const Slot* const slot = find(handle))
        leave(*slot->troupe, slot->instance);
}

void Player::remove_all()
{
    for (const auto& troupe : m_troupes)
        for (u32 i = 0; i < troupe->instances.size(); ++i)
            if (troupe->folds[i / instance_lanes].living >> i % instance_lanes & 1)
                leave(*troupe, i);
    for (Channel& channel : m_channels)
        channel.now.clear(), channel.next.clear();
}

bool Player::is_stopping(const Handle handle) const
{
    const Slot* const slot = find(handle);
    return slot && slot->troupe->instances[slot->instance].stopping;
}

void Player::place(const Handle handle, const Placement& place)
{
    if (Instance* const it = instance_of(handle))
    {
        it->place = place;
        it->follows = true;
    }
}

void Player::place(const Handle handle, const Placement& place, const Fvector& velocity)
{
    if (Instance* const it = instance_of(handle))
    {
        it->place = place;
        it->velocity = velocity;
        it->follows = false;
    }
}

void Player::pause(const Handle handle, const bool paused)
{
    if (Instance* const it = instance_of(handle))
        it->paused = paused;
}

void Player::hide(const Handle handle, const bool hidden)
{
    if (Instance* const it = instance_of(handle))
        it->hidden = hidden;
}

void Player::set_speed(const Handle handle, const float speed)
{
    if (Instance* const it = instance_of(handle))
        it->speed = std::max(speed, 0.f);
}

bool Player::set(const Handle handle, const std::string_view name, const std::span<const float> value)
{
    const Slot* const slot = find(handle);
    if (!slot)
        return false;
    for (const User& user : slot->troupe->effect->users)
        if (std::string_view(user.name).substr(5) == name && value.size() >= user.type.width)
        {
            if (user.slot != no_slot)
                for (u32 i = 0; i < user.type.width; ++i)
                {
                    const float number = value[i];
                    slot->troupe->numbers(slot->instance)[(user.slot + i) * instance_lanes] = user.type.kind == Kind::Float ? number
                        : user.type.kind == Kind::Int                                                                    ? std::bit_cast<float>(s32(number))
                                                                                      : std::bit_cast<float>(number != 0 ? ~0u : 0u);
                }
            return true;
        }
    return false;
}

Placement Player::place_of(const Handle handle) const
{
    const Slot* const slot = find(handle);
    return slot ? slot->troupe->instances[slot->instance].place : Placement{};
}

Box Player::bounds_of(const Handle handle) const
{
    const Slot* const slot = find(handle);
    return slot ? slot->troupe->instances[slot->instance].bounds : Box{};
}

u32 Player::particles_of(const Handle handle) const
{
    const Slot* const slot = find(handle);
    return slot ? slot->troupe->instances[slot->instance].living : 0;
}

bool Player::tell(const std::string_view channel, const std::span<const float> numbers)
{
    const auto known = std::ranges::find(m_channels, channel, &Channel::name);
    if (known == m_channels.end() || numbers.size() != known->record.slots)
        return false;
    known->next.numbers.insert(known->next.numbers.end(), numbers.begin(), numbers.end());
    ++known->next.count;
    return true;
}

void Player::set_quality(const u32 quality)
{
    m_quality = quality;
    for (const auto& troupe : m_troupes)
    {
        troupe->set_quality(quality);
        if (troupe->kind != no_slot)
            m_kinds[troupe->kind].most = u32(troupe->effect->kind_settings.number_at("most", 0, quality));
    }
}

void Player::replace(const std::shared_ptr<const Effect>& before, const std::shared_ptr<const Effect>& now)
{
    const auto known = m_known.find(before.get());
    if (known == m_known.end())
        return;
    const u32 number = known->second;
    const std::unique_ptr<Troupe> old = std::move(m_troupes[number]);
    m_known.erase(known);
    // The new one is made at the end and takes the old one's place.
    Troupe& made = troupe_of(now);
    m_known[now.get()] = number;
    for (u32 i = 0; i < old->instances.size(); ++i)
    {
        if ((old->folds[i / instance_lanes].living >> i % instance_lanes & 1) == 0)
            continue;
        const Instance& was = old->instances[i];
        const u32 instance = made.enter();
        Instance& it = made.instances[instance];
        it.place = was.place;
        it.before = was.place.position;
        it.velocity = was.velocity;
        it.follows = was.follows;
        it.handle = was.handle;
        it.seed = was.seed;
        it.speed = was.speed;
        it.stopping = was.stopping;
        it.paused = was.paused;
        it.hidden = was.hidden;
        it.in_hand = was.in_hand;
        m_slots[it.handle].troupe = &made;
        m_slots[it.handle].instance = instance;
        for (const User& user : now->users)
            for (const User& of_old : old->effect->users)
                if (user.name == of_old.name && user.type == of_old.type && user.slot != no_slot && of_old.slot != no_slot)
                    for (u32 k = 0; k < user.type.width; ++k)
                        made.numbers(instance)[(user.slot + k) * instance_lanes] = old->numbers(i)[(of_old.slot + k) * instance_lanes];
    }
    m_troupes[number] = std::move(m_troupes.back());
    m_troupes.pop_back();
    // Who plays effects from its particles looks for them again.
    for (const auto& troupe : m_troupes)
        std::ranges::fill(troupe->children, nullptr);
}

// ------------------------------------------------------------------------------------------------------------- One tick

void Player::tick(const Moment& moment)
{
    const auto began = std::chrono::steady_clock::now();
    m_moment = moment;
    m_time += moment.dt;
    m_numbers = {m_time, moment.viewer.position, moment.viewer.forward, moment.viewer.up, moment.viewer.right, moment.wind, m_quality};
    for (Channel& channel : m_channels)
    {
        std::swap(channel.now, channel.next);
        channel.next.clear();
        if (m_listener)
            for (u32 row = 0; row < channel.now.count; ++row)
                m_listener({channel.name, &channel.record, std::span(channel.now.numbers).subspan(row * channel.now.width, channel.now.width)});
    }

    const u32 refused = m_count.refused;
    m_count = {};
    m_count.refused = refused;
    m_jobs.clear();
    for (const auto& troupe : m_troupes)
    {
        m_count.effects += troupe->playing != 0;
        m_count.instances += troupe->playing;
        if (!troupe->playing)
            continue;
        for (u32 fold = 0; fold < troupe->folds.size(); ++fold)
        {
            if (!troupe->folds[fold].living)
                continue;
            u32 cost = 64;
            for (u32 i = 0; i < instance_lanes; ++i)
                cost += troupe->instances[fold * instance_lanes + i].living * 8 + 16;
            m_jobs.push_back({troupe.get(), fold, cost});
        }
    }

    // Folds that lie side by side are one task until there is work enough in it.
    std::vector<u32> tasks{0};
    for (u32 i = 0, cost = 0; i < m_jobs.size(); ++i)
    {
        cost += m_jobs[i].cost;
        if (cost >= job_cost || i + 1 == m_jobs.size())
        {
            tasks.push_back(i + 1);
            cost = 0;
        }
    }
    std::vector<Outcome> outcomes(tasks.size() - 1);
    xr_parallel_for("Effects", TaskRange<size_t>(0, outcomes.size(), 1), [&](const TaskRange<size_t>& range) {
        for (size_t task = range.begin(); task < range.end(); ++task)
            for (u32 job = tasks[task]; job < tasks[task + 1]; ++job)
                tick_fold(*m_jobs[job].troupe, m_jobs[job].fold, outcomes[task]);
    });
    for (Outcome& outcome : outcomes)
        settle(outcome);

    const float spent = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
    m_count.milliseconds = spent;
    if (m_budget > 0)
        m_pressure = std::clamp(m_pressure + (spent / m_budget - 1) * 0.05f, 0.f, 1.f);
}

void Player::settle(Outcome& outcome)
{
    m_count.ticked += outcome.ticked;
    m_count.asleep += outcome.asleep;
    m_count.particles += outcome.particles;
    m_count.born += outcome.born;
    for (auto& [channel, rows] : outcome.told)
        m_channels[channel].next.append(rows);
    for (const auto& [troupe, instance] : outcome.over)
        leave(*troupe, instance);
    for (const Calling& calling : outcome.played)
    {
        auto& child = calling.by->children[calling.child];
        if (!child)
            child = m_find(calling.by->effect->children[calling.child]);
        if (child)
            play(child, calling.start);
    }
}

// Whether it goes on in this frame; how much time it has to live through stands in `waiting`.
bool Player::weigh(const Troupe& troupe, Instance& it, const u32 instance, Outcome& outcome) const
{
    const Limits& limits = troupe.limits;
    const Viewer& viewer = m_moment.viewer;
    const float dt = m_moment.dt * it.speed;
    if (it.fresh)
        it.bounds = {it.place.position, it.place.position};
    it.distance = viewer.position.distance_to(it.place.position);
    it.is_visible = !it.hidden && viewer.sees(it.bounds);
    it.unseen = it.is_visible ? 0 : it.unseen + m_moment.dt;
    if (it.paused)
        return false;

    const float relief = 1 - 0.5f * m_pressure * limits.weight;
    const float distance = limits.distance * relief;
    const bool too_far = limits.distance > 0 && it.distance > distance;
    const bool out_of_sight = limits.sleeps_unseen && !it.fresh && it.unseen > limits.unseen;
    const Reaction reaction = too_far ? limits.culled : limits.hidden;
    it.asleep = (too_far || out_of_sight) && reaction == Reaction::Rest;
    if (it.asleep)
    {
        ++outcome.asleep;
        return false;
    }
    if (too_far || out_of_sight)
    {
        if (reaction == Reaction::Remove)
        {
            outcome.over.emplace_back(const_cast<Troupe*>(&troupe), instance);
            return false;
        }
        it.stopping = true;
    }
    it.spawn_scale = relief;
    if (limits.distance > 0 && it.distance > limits.fade * relief)
        it.spawn_scale *= std::clamp((distance - it.distance) / std::max(distance - limits.fade * relief, 0.01f), 0.f, 1.f);
    it.waiting += dt;
    ++it.skipped;
    if (limits.tick > 0)
        return it.fresh || it.waiting >= limits.tick;
    if (limits.lod && !it.fresh)
    {
        // What is small in the picture or out of it goes on with every second or fourth frame, but ten times a second at least.
        const float size = it.bounds.least.distance_to(it.bounds.greatest) * viewer.size_at_one / std::max(it.distance, 0.1f);
        const u32 every = !it.is_visible ? 8 : size < 0.01f ? 4 : size < 0.04f ? 2 : 1;
        if ((it.skipped + instance) % every && it.waiting < longest_tick)
            return false;
    }
    return true;
}

void Player::tick_fold(Troupe& troupe, const u32 fold, Outcome& outcome)
{
    const auto began = std::chrono::steady_clock::now();
    std::array<float, instance_lanes> dt{};
    std::array<u32, instance_lanes> times{};
    u32 most = 0;
    const u32 living = troupe.folds[fold].living;
    for (u32 lanes = living; lanes; lanes &= lanes - 1)
    {
        const u32 lane = u32(std::countr_zero(lanes)), instance = fold * instance_lanes + lane;
        Instance& it = troupe.instances[instance];
        if (!weigh(troupe, it, instance, outcome))
        {
            outcome.particles += it.living;
            continue;
        }
        if (const float even = troupe.limits.tick; even > 0)
        {
            times[lane] = std::min(u32(it.waiting / even) + u32(it.fresh && it.waiting < even), most_ticks);
            dt[lane] = even;
            it.waiting = it.fresh ? 0 : std::fmod(it.waiting, even);
        }
        else
        {
            times[lane] = std::clamp(u32(std::ceil(it.waiting / longest_tick)), 1u, most_ticks);
            dt[lane] = std::min(it.waiting / float(times[lane]), longest_tick);
            it.waiting = 0;
        }
        it.skipped = 0;
        most = std::max(most, times[lane]);
        ++outcome.ticked;
    }

    for (u32 time = 0; time < most; ++time)
    {
        u32 who = 0, fresh = 0;
        for (u32 lane = 0; lane < instance_lanes; ++lane)
            if (times[lane] > time)
            {
                who |= 1u << lane;
                fresh |= u32(troupe.instances[fold * instance_lanes + lane].fresh) << lane;
            }
        float* const numbers = troupe.folds[fold].numbers.get();
        const auto keep_before = [&](const u32 whose) {
            for (const auto& [now, before] : troupe.effect->before)
                for (u32 lanes = whose; lanes; lanes &= lanes - 1)
                {
                    const u32 lane = u32(std::countr_zero(lanes));
                    numbers[before * instance_lanes + lane] = numbers[now * instance_lanes + lane];
                }
        };
        keep_before(who);
        tell(troupe, fold, who, dt);
        if (fresh && troupe.start)
            run_instances(troupe, troupe.start, fold, fresh);
        if (troupe.update)
            run_instances(troupe, troupe.update, fold, who);
        // Before its first tick an effect was where it is.
        keep_before(fresh);
        for (u32 lanes = who; lanes; lanes &= lanes - 1)
        {
            const u32 lane = u32(std::countr_zero(lanes));
            live(troupe, fold * instance_lanes + lane, dt[lane], outcome);
        }
    }

    for (u32 lane = 0; lane < instance_lanes; ++lane)
    {
        if (!times[lane])
            continue;
        const u32 instance = fold * instance_lanes + lane;
        Instance& it = troupe.instances[instance];
        outcome.particles += it.living;
        if (!it.living && troupe.is_over(instance))
            outcome.over.emplace_back(&troupe, instance);
        else
            measure(troupe, instance);
    }
    const float spent = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
    std::atomic_ref(troupe.cost).fetch_add(spent, std::memory_order_relaxed);
}

void Player::tell(Troupe& troupe, const u32 fold, u32 who, const std::span<const float> dt) const
{
    float* const numbers = troupe.folds[fold].numbers.get();
    for (; who; who &= who - 1)
    {
        const u32 lane = u32(std::countr_zero(who)), instance = fold * instance_lanes + lane;
        Instance& it = troupe.instances[instance];
        const float step = dt[lane];
        if (it.follows && step > 0)
            it.velocity.sub(it.place.position, it.before).div(step);
        const InstanceNumbers own{step, it.ticks, it.place.position, it.before, it.velocity, it.place.rotation, it.place.scale, it.distance,
            it.unseen, it.seed, it.between, it.stopping ? ~0u : 0u};
        it.before = it.place.position;
        for (const Troupe::Telling& telling : troupe.tellings)
        {
            float* const to = numbers + telling.slot * instance_lanes + lane;
            if (telling.of == Troupe::Telling::Of::Count)
                *to = std::bit_cast<float>(troupe.crowd(instance, telling.emitter).living);
            else if (telling.of == Troupe::Telling::Of::SpawnScale)
                *to = it.spawn_scale;
            else
            {
                const float* const from = (telling.of == Troupe::Telling::Of::Tick ? reinterpret_cast<const float*>(&m_numbers) :
                                                                                    reinterpret_cast<const float*>(&own)) + telling.from;
                for (u32 i = 0; i < telling.width; ++i)
                    to[i * instance_lanes] = from[i];
            }
        }
    }
}

// The program runs for the whole fold; whose turn it is not get their numbers back.
void Player::run_instances(const Troupe& troupe, const Act& act, const u32 fold, const u32 who) const
{
    float* const numbers = troupe.folds[fold].numbers.get();
    const u32 others = troupe.folds[fold].living & ~who;
    const Turn turn{.attributes = numbers, .instance = numbers, .constants = act.constants, .tables = tables::begin(), .world = m_world,
        .lanes = instance_lanes};
    if (!others)
    {
        act.runner->run(turn);
        return;
    }
    const size_t count = size_t(troupe.effect->instance.slots) * instance_lanes;
    const ScratchScope scratch;
    float* const before = static_cast<float*>(scratch.take(count * sizeof(float), 64));
    std::memcpy(before, numbers, count * sizeof(float));
    act.runner->run(turn);
    for (size_t row = 0; row < count; row += instance_lanes)
        for (u32 lanes = others; lanes; lanes &= lanes - 1)
        {
            const u32 lane = u32(std::countr_zero(lanes));
            numbers[row + lane] = before[row + lane];
        }
}

// The particles of one instance live through a tick: the older ones first, then who is born in it.
void Player::live(Troupe& troupe, const u32 instance, const float dt, Outcome& outcome) const
{
    Instance& it = troupe.instances[instance];
    const float* const numbers = troupe.numbers(instance);
    it.living = 0;
    for (u32 number = 0; number < troupe.parts.size(); ++number)
    {
        const Troupe::Part& part = troupe.parts[number];
        if (!part.spawn || !part.active)
            continue;
        Crowd& crowd = troupe.crowd(instance, number);
        const Emitter& emitter = *part.emitter;
        if (part.tells)
        {
            if (!crowd.told)
                crowd.told = std::make_unique<Teller>();
            crowd.told->events.resize(emitter.events.size());
            for (EventRows& rows : crowd.told->events)
                rows.clear();
            crowd.told->played.clear();
        }
        const auto turn_of = [&](const Act& act, float* const attributes, const u32 lanes, Teller* const teller) {
            return Turn{.attributes = attributes, .instance = numbers, .constants = act.constants, .tables = tables::begin(), .world = m_world,
                .teller = teller, .lanes = lanes};
        };

        const auto pass = [&](const Act& act) {
            const auto run = [&](const u32 first, const u32 end, Teller* const teller) {
                for (u32 i = first; i < end; ++i)
                {
                    Page& page = crowd.pages[i];
                    const u64 living = act.runner->run(turn_of(act, page.numbers.get(), page.lanes, teller));
                    if (u32(std::popcount(living)) != page.lanes)
                        page.lanes = close_ranks(page, emitter.particle.slots, part.lanes, living);
                }
            };
            const u32 pages = crowd.pages.size();
            if (pages <= shared_pages * 2)
                run(0, pages, crowd.told.get());
            else
            {
                std::vector<Teller> tellers(part.tells ? (pages + shared_pages - 1) / shared_pages : 0);
                for (Teller& teller : tellers)
                    teller.events.resize(emitter.events.size());
                xr_parallel_for("Effects: a crowd", TaskRange<u32>(0, pages, shared_pages), [&](const TaskRange<u32>& range) {
                    run(range.begin(), range.end(), tellers.empty() ? nullptr : &tellers[range.begin() / shared_pages]);
                });
                for (const Teller& teller : tellers)
                {
                    for (u32 i = 0; i < teller.events.size(); ++i)
                        crowd.told->events[i].append(teller.events[i]);
                    crowd.told->played.insert(crowd.told->played.end(), teller.played.begin(), teller.played.end());
                }
            }
            fill_pages(crowd, part);
            crowd.living = 0;
            for (u32 i = 0; i < crowd.pages.size(); ++i)
                crowd.living += crowd.pages[i].lanes;
        };
        if (part.update && crowd.living)
            pass(part.update);

        const ScratchScope scratch;
        float* born = nullptr;
        u32 born_slots = 0;
        const auto room_for = [&](const Births& births) {
            const u32 slots = std::max(births.slots, 1u);
            if (born_slots < slots)
            {
                born = static_cast<float*>(scratch.take(size_t(slots) * part.lanes * sizeof(float), 64));
                born_slots = slots;
            }
        };
        const auto bear = [&](const Act& act, const u32 lanes) {
            const u64 living = act.runner->run(turn_of(act, born, lanes, crowd.told.get()));
            join(crowd, part, born, lanes, living);
            outcome.born += lanes;
        };
        const auto column = [&](const u32 slot) { return born + slot * part.lanes; };

        for (const Spawner& spawner : emitter.spawners)
        {
            const s32 asked = s32(troupe.whole(instance, spawner.count));
            const u32 count = std::min(u32(std::max(asked, 0)), emitter.most - std::min(crowd.living, emitter.most));
            if (!count)
                continue;
            const Births& births = part.births;
            room_for(births);
            const float first = troupe.number(instance, spawner.first), every = troupe.number(instance, spawner.every);
            const u32 group = troupe.whole(instance, spawner.group);
            const float of_tick = dt > 0 ? 1 / dt : 0;
            for (u32 begin = 0; begin < count; begin += part.lanes)
            {
                const u32 lanes = std::min(count - begin, part.lanes);
                const float at = first + every * float(begin);
                if (births.fraction != no_slot)
                    simd::effects_columns->ramp(column(births.fraction), at * of_tick, every * of_tick, lanes);
                if (births.dt != no_slot)
                    simd::effects_columns->ramp(column(births.dt), dt - at, -every, lanes);
                if (births.id != no_slot)
                    for (u32 i = 0; i < lanes; ++i)
                        reinterpret_cast<u32*>(column(births.id))[i] = crowd.next + i;
                if (births.index != no_slot)
                    for (u32 i = 0; i < lanes; ++i)
                        reinterpret_cast<u32*>(column(births.index))[i] = begin + i;
                if (births.count != no_slot)
                    fill(column(births.count), lanes, count);
                if (births.group != no_slot)
                    fill(column(births.group), lanes, group);
                crowd.next += lanes;
                bear(part.spawn, lanes);
            }
        }

        for (u32 i = 0; i < part.heard.size(); ++i)
        {
            const Troupe::Part::Heard& heard = part.heard[i];
            const Handler& handler = emitter.handlers[i];
            const Teller* const teller = heard.channel == no_slot ? troupe.crowd(instance, handler.emitter).told.get() : nullptr;
            if ((heard.channel == no_slot && !teller) || it.stopping)
                continue;
            const EventRows& rows = teller ? teller->events[heard.event] : m_channels[heard.channel].now;
            // Its own births may tell more of the same while they are answered: that is not answered in this tick.
            const u32 rows_count = rows.count;
            const Births& births = heard.births;
            u32 lanes = 0, index = 0;
            for (u32 row = 0; row < rows_count; ++row)
            {
                u32 dice = scatter(it.seed ^ scatter(it.ticks * 0x9e3779b9u + row * 0x85ebca6bu + i * 0xc2b2ae35u + number));
                if (handler.chance < 1 && unit(dice) >= handler.chance)
                    continue;
                dice = scatter(dice + 1);
                const u32 count = handler.least + (handler.most > handler.least ? dice % (handler.most - handler.least + 1) : 0);
                for (index = 0; index < count && crowd.living + lanes < emitter.most; ++index)
                {
                    room_for(births);
                    for (const auto& [from, to] : handler.taken)
                        column(part.emitter->particle.slots + to)[lanes] = rows.numbers[row * rows.width + from];
                    const auto put = [&](const u32 slot, const u32 bits) {
                        if (slot != no_slot)
                            reinterpret_cast<u32*>(column(slot))[lanes] = bits;
                    };
                    put(births.fraction, std::bit_cast<u32>(1.f));
                    put(births.dt, 0);
                    put(births.id, crowd.next++);
                    put(births.index, index);
                    put(births.count, count);
                    put(births.group, 0);
                    if (++lanes == part.lanes)
                        bear(heard.spawn, std::exchange(lanes, 0));
                }
            }
            if (lanes)
                bear(heard.spawn, lanes);
        }

        for (u32 i = 0; i < part.stages.size(); ++i)
            for (u32 time = 0; time < emitter.stages[i].repeats && crowd.living; ++time)
                pass(part.stages[i]);
        it.living += crowd.living;

        if (!part.tells)
            continue;
        for (u32 i = 0; i < part.channels.size(); ++i)
            if (part.channels[i] != no_slot && crowd.told->events[i].count)
                outcome.told.emplace_back(part.channels[i], crowd.told->events[i]);
        for (const Played& played : crowd.told->played)
        {
            Placement place;
            const float* const n = played.numbers;
            place.position = {n[0], n[1], n[2]};
            place.rotation = {n[3], n[4], n[5], n[6]};
            place.scale = {n[10], n[10], n[10]};
            Fvector velocity{n[7], n[8], n[9]};
            if (emitter.local)
            {
                place = it.place.of_inner(place);
                velocity = it.place.way(velocity);
            }
            outcome.played.push_back({&troupe, played.child, {.place = place, .velocity = velocity}});
        }
    }
    ++it.ticks;
    it.fresh = false;
}

// The box in the world that everything of an instance is within.
void Player::measure(Troupe& troupe, const u32 instance) const
{
    Instance& it = troupe.instances[instance];
    Box whole;
    for (u32 number = 0; number < troupe.parts.size(); ++number)
    {
        const Troupe::Part& part = troupe.parts[number];
        const Emitter& emitter = *part.emitter;
        const Crowd& crowd = troupe.crowd(instance, number);
        if (!crowd.living)
            continue;
        const auto constant = [](const Kept& kept) { return std::bit_cast<float>(kept.bits); };
        Box box;
        float reach = 0;
        const bool still = emitter.place[0].slot == no_slot;
        if (still)
        {
            box.least = {constant(emitter.place[0]), constant(emitter.place[1]), constant(emitter.place[2])};
            box.greatest = box.least;
        }
        for (u32 i = 0; i < crowd.pages.size(); ++i)
        {
            const Page& page = crowd.pages[i];
            const auto column = [&](const Kept& kept) { return page.numbers.get() + kept.slot * part.lanes; };
            if (!still)
                simd::effects_columns->widen(column(emitter.place[0]), column(emitter.place[1]), column(emitter.place[2]), page.lanes, &box.least.x);
        }
        for (const Reach& one : emitter.reach)
        {
            float greatest = 0;
            for (u32 part_of = 0; part_of < one.width; ++part_of)
            {
                const Kept& kept = one.parts[part_of];
                if (kept.slot == no_slot)
                    greatest = std::max(greatest, _abs(constant(kept)));
                else
                    for (u32 i = 0; i < crowd.pages.size(); ++i)
                        greatest = simd::effects_columns->greatest(crowd.pages[i].numbers.get() + kept.slot * part.lanes, crowd.pages[i].lanes, greatest);
            }
            reach = std::max(reach, greatest * one.factor);
        }
        if (emitter.local)
            move_box(box, it.place);
        const Fvector around{reach, reach, reach};
        whole.least.min(box.least.sub(around));
        whole.greatest.max(box.greatest.add(around));
    }
    if (whole.is_empty())
        whole = {it.place.position, it.place.position};
    const Fvector margin{troupe.limits.margin, troupe.limits.margin, troupe.limits.margin};
    it.bounds = {whole.least.sub(margin), whole.greatest.add(margin)};
}
} // namespace effects
