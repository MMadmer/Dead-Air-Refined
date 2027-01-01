// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Player.h"
#include "Columns.h"
#include "Pace.h"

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
constexpr float beyond = 1e18f;       // metres: farther than any reach, and its square is still a number
constexpr u32 job_cost = 4096;       // lanes times steps of work that is worth a task of its own
constexpr u32 shared_pages = 4;      // of one emitter that a task takes

// configs\engine\effects.ltx
struct BudgetRules
{
    u32 most_playing;
    float pressure, relief, usual_cost;

    void Read(const Tuning::Section& in)
    {
        in(most_playing, "most_playing", 1);
        in(pressure, "pressure");
        in(relief, "relief", 0.f, 1.f);
        in(usual_cost, "usual_cost", 0.f, 1.f);
    }
};
const Tuning::Table<BudgetRules> g_effect_budget{"engine_effects_budget"};

struct CrowdRules
{
    Fvector2 levels_hold;
    u32 unseen_times, gathered_every, gathered_every_levels, fresh_part;
    float spread, slowest;

    void Read(const Tuning::Section& in)
    {
        in(levels_hold, "levels_hold", 0.f, flt_max);
        in(unseen_times, "unseen_times", 1);
        in(gathered_every, "gathered_every", 1);
        in(gathered_every_levels, "gathered_every_levels", 1);
        in(spread, "spread");
        in(fresh_part, "fresh_part", 1);
        in(slowest, "slowest", 1.f);
    }
};
const Tuning::Table<CrowdRules> g_crowds{"engine_effects_crowds"};

struct CardCrowds
{
    float reach, late;

    void Read(const Tuning::Section& in)
    {
        in(reach, "reach");
        in(late, "late");
    }
};
const Tuning::Table<CardCrowds> g_card_crowds{"engine_effects_card"};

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
        if (crowd.herd && crowd.pages.size() <= crowd.herd->looks.size())
            crowd.herd->looks[crowd.pages.size() - 1].lanes = 0;
        crowd.living += run;
        living &= run >= 64 ? 0 : ~(((1ull << run) - 1) << first);
    }
}

// Whether a page goes on with this tick at one of the first so many levels.
bool takes_part(const Crowd& crowd, const u32 page, const u32 levels)
{
    if (!crowd.herd || page >= crowd.herd->looks.size())
        return true;
    const Herd::Look& look = crowd.herd->looks[page];
    return look.goes && look.level < levels;
}

void fill(float* const column, const u32 lanes, const u32 bits)
{
    std::fill_n(reinterpret_cast<u32*>(column), lanes, bits);
}

// Who is born of the rows of an event from the first asked for, `room` of them at most: the row, which of its births it is and how many it has.
template <typename Bear>
void answer(const Instance& it, const Handler& handler, const u32 emitter, const u32 number, const u32 first, const u32 rows, u32 room, Bear&& bear)
{
    for (u32 row = first; row < rows; ++row)
    {
        u32 dice = scatter(it.seed ^ scatter(it.ticks * 0x9e3779b9u + row * 0x85ebca6bu + number * 0xc2b2ae35u + emitter));
        if (handler.chance < 1 && unit(dice) >= handler.chance)
            continue;
        dice = scatter(dice + 1);
        const u32 count = handler.least + (handler.most > handler.least ? dice % (handler.most - handler.least + 1) : 0);
        for (u32 index = 0; index < count && room; ++index, --room)
            bear(row, index, count);
    }
}

} // namespace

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

bool Viewer::sees(const Box& box) const { return in_sight(box, {}); }
bool Viewer::sees_shadow(const Box& box) const { return shadows.square_magnitude() > 0 && in_sight(box, shadows); }

// Of a box drawn out along a way.
bool Viewer::in_sight(const Box& box, const Fvector& way) const
{
    if (box.is_empty())
        return false;
    for (u32 i = 0; i < sides_count; ++i)
    {
        const Fplane& side = sides[i];
        const Fvector inner{side.n.x > 0 ? box.greatest.x : box.least.x, side.n.y > 0 ? box.greatest.y : box.least.y,
            side.n.z > 0 ? box.greatest.z : box.least.z};
        if (side.n.dotproduct(inner) + side.d + std::max(side.n.dotproduct(way), 0.f) < 0)
            return false;
    }
    return true;
}

float Viewer::share_at(const float distance) const
{
    return farthest > 0 ? std::clamp((farthest - distance) / (farthest * g_effect_sight->fades_over), 0.f, 1.f) : 1.f;
}

Player::Player(Find find, const World* const world) : m_find(std::move(find)), m_world(world) {}
Player::~Player() = default;

// ----------------------------------------------------------------------------------------------- What the game asks for

static bool same_record(const Layout& a, const Layout& b)
{
    return std::ranges::equal(a.entries, b.entries, [](const Layout::Entry& x, const Layout::Entry& y) { return x.name == y.name && x.type == y.type && x.slot == y.slot; });
}

u32 Player::channel_named(const std::string_view name, const Layout& record)
{
    bool is_known = false;
    for (u32 number = 0; number < m_channels.size(); ++number)
        if (m_channels[number].name == name)
        {
            is_known = true;
            if (same_record(m_channels[number].record, record))
                return number;
        }
    // Whoever declares it otherwise speaks of another channel. Scripts are given the last one.
    if (is_known)
        Msg("! [effects] the channel '%.*s' is declared with other numbers than before: those who use one do not hear the other", int(name.size()), name.data());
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
        // Of its kind the one that matters least goes: the farthest, if it is farther than the new one, or the one that has played longest.
        float farthest = limits.oldest_yields ? 0 : distance;
        for (const auto& other : m_troupes)
            if (is_rival(*other))
                for (u32 i = 0; i < other->instances.size(); ++i)
                {
                    const Instance& it = other->instances[i];
                    if ((other->folds[i / instance_lanes].living >> i % instance_lanes & 1) == 0 || it.stopping)
                        continue;
                    const float d = limits.oldest_yields ? float(it.ticks) : m_moment.viewer.position.distance_to(it.place.position);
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
    const bool too_many = m_slots.size() - m_free.size() >= g_effect_budget->most_playing;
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
    it.repeats = start.repeats;
    it.body = start.body;
    it.handle = index;
    m_seed = scatter(m_seed + 0x9e3779b9u);
    const float own = effect->settings.number("seed", 0);
    it.seed = start.seed ? start.seed : own != 0 ? u32(own) : m_seed;
    return {index, slot.generation};
}

void Player::leave(Troupe& troupe, const u32 instance)
{
    const u32 index = troupe.instances[instance].handle;
    if (const u32 ticket = troupe.instances[instance].ticket)
        m_carried.erase(ticket);
    // Its sounds end by themselves; the effects do when they are weighed next.
    if (troupe.instances[instance].carries)
        std::erase_if(m_carried, [&](const auto& one) { return !one.second.child && one.second.whose.index == index; });
    for (u32 part = 0; part < troupe.parts.size(); ++part)
        if (const auto& crowd = troupe.crowd(instance, part).card)
            m_keeper.release(*crowd);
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

void Player::restart(const Handle handle)
{
    if (Instance* const it = instance_of(handle))
    {
        it->fresh = true;
        it->stopping = false;
        it->rest();
    }
}

void Player::remove(const Handle handle)
{
    if (const Slot* const slot = find(handle))
        leave(*slot->troupe, slot->instance);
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

const Layout* Player::record_of(const std::string_view channel) const
{
    const u32 number = last_channel(channel);
    return number == no_slot ? nullptr : &m_channels[number].record;
}

u32 Player::last_channel(const std::string_view name) const
{
    for (u32 number = u32(m_channels.size()); number--;)
        if (m_channels[number].name == name)
            return number;
    return no_slot;
}

bool Player::tell(const std::string_view channel, const std::span<const float> numbers)
{
    const u32 number = last_channel(channel);
    if (number == no_slot || numbers.size() != m_channels[number].record.slots)
        return false;
    Channel& known = m_channels[number];
    known.next.append({known.record.slots, 1, {numbers.begin(), numbers.end()}});
    known.next_from.push_back({{}, no_slot, known.next.count});
    return true;
}

bool Player::tell(const Handle handle, const std::string_view channel, const std::span<const float> numbers)
{
    Instance* const it = instance_of(handle);
    const u32 number = last_channel(channel);
    if (!it || number == no_slot || numbers.size() != m_channels[number].record.slots)
        return false;
    auto told = std::ranges::find(it->told, number, [](const auto& one) { return one.first; });
    if (told == it->told.end())
        told = it->told.insert(told, {number, {}});
    told->second.append({m_channels[number].record.slots, 1, {numbers.begin(), numbers.end()}});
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
    for (const Crowd& crowd : old->crowds)
        if (crowd.card)
            m_keeper.release(*crowd.card);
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
        it.repeats = was.repeats;
        it.body = was.body;
        it.ticket = was.ticket;
        it.carrier = was.carrier;
        it.carrier_generation = was.carrier_generation;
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
    for (const Instance& was : old->instances)
        if (was.carries && m_slots[was.handle].troupe == m_troupes[number].get())
            let_go({was.handle, m_slots[was.handle].generation});
    // Who plays effects from its particles looks for them again.
    for (const auto& troupe : m_troupes)
        std::ranges::fill(troupe->children, nullptr);
}

void Player::let_go(const Handle whose)
{
    std::erase_if(m_carried, [&](const auto& one) {
        const auto& [ticket, carried] = one;
        if (carried.whose != whose)
            return false;
        if (carried.child)
            stop(carried.child);
        else
            m_waiting.push_back({Played::Deed::Ends, ticket, {}, carried.position, carried.volume, carried.pitch, true, whose});
        return !carried.child;
    });
}

// ------------------------------------------------------------------------------------------------------------- One tick

void Player::tick(const Moment& moment)
{
    const auto began = std::chrono::steady_clock::now();
    m_moment = moment;
    m_time += moment.dt;
    m_numbers = {m_time, moment.viewer.position, moment.viewer.forward, moment.viewer.up, moment.viewer.right, moment.wind, moment.open_wind,
        moment.gusts, m_quality};
    for (Channel& channel : m_channels)
    {
        std::swap(channel.now, channel.next);
        std::swap(channel.now_from, channel.next_from);
        channel.next.clear();
        channel.next_from.clear();
    }
    if (std::ranges::any_of(m_ears, [](const auto& ear) { return bool(ear); }))
        // (Who listens may play another effect, and with it come other channels.)
        for (u32 number = 0; number < m_channels.size(); ++number)
        {
            u32 row = 0;
            for (u32 i = 0; i < m_channels[number].now_from.size(); ++i)
                for (const Channel::Origin from = m_channels[number].now_from[i]; row < from.rows; ++row)
                {
                    for (const auto& ear : m_ears)
                    {
                        const Channel& channel = m_channels[number];
                        if (ear)
                            ear({channel.name, &channel.record, std::span(channel.now.numbers).subspan(size_t(row) * channel.now.width, channel.now.width),
                                from.by, from.emitter});
                    }
                }
        }

    const u32 refused = m_count.refused;
    m_count = {};
    m_count.refused = refused;
    m_jobs.clear();
    for (const auto& troupe : m_troupes)
    {
        m_count.effects += troupe->playing != 0;
        troupe->usual_cost += (std::exchange(troupe->cost, 0.f) - troupe->usual_cost) * g_effect_budget->usual_cost;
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
    m_sounds.clear();
    std::swap(m_sounds, m_waiting);
    m_card_goes_on = m_keeper.begin();
    std::vector<Outcome> outcomes(tasks.size() - 1);
    xr_parallel_for("Effects", TaskRange<size_t>(0, outcomes.size(), 1), [&](const TaskRange<size_t>& range) {
        for (size_t task = range.begin(); task < range.end(); ++task)
            for (u32 job = tasks[task]; job < tasks[task + 1]; ++job)
                tick_fold(*m_jobs[job].troupe, m_jobs[job].fold, outcomes[task]);
    });
    size_t rounds = 0;
    for (const Outcome& outcome : outcomes)
        rounds = std::max(rounds, outcome.card.size());
    for (size_t time = 0; time < rounds; ++time)
    {
        card::Work* whole = nullptr;
        for (Outcome& outcome : outcomes)
        {
            if (time >= outcome.card.size() || outcome.card[time].asks.empty())
                continue;
            if (whole)
                whole->add(outcome.card[time]);
            else
                whole = &outcome.card[time];
        }
        if (whole)
            m_keeper.add_round(*whole);
    }
    // What is over leaves first: an effect that begins may make room for itself by sending another one away.
    for (const Outcome& outcome : outcomes)
        for (const auto& [troupe, instance] : outcome.over)
            leave(*troupe, instance);
    for (Outcome& outcome : outcomes)
        settle(outcome);

    const float spent = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
    m_count.milliseconds = spent;
    m_pressure = m_budget > 0 ? std::clamp(m_pressure + (spent / m_budget - 1) * g_effect_budget->pressure, 0.f, 1.f) : 0.f;
}

void Player::settle(Outcome& outcome)
{
    m_count.ticked += outcome.ticked;
    m_count.asleep += outcome.asleep;
    m_count.particles += outcome.particles;
    m_count.born += outcome.born;
    for (const Told& told : outcome.told)
    {
        Channel& channel = m_channels[told.channel];
        channel.next.append(told.rows);
        channel.next_from.push_back({told.by, told.emitter, channel.next.count});
    }
    for (const Calling& calling : outcome.played)
    {
        const bool begins = calling.deed == Played::Deed::Begins;
        const auto known = begins ? m_carried.end() : m_carried.find(calling.which);
        // What is not known as an effect is a sound, one that plays once and is not kept, when nothing is known of it at all.
        if (begins ? (calling.which & Played::sound) != 0 : known == m_carried.end() || !known->second.child)
        {
            const Carried sound{calling.whose, {}, begins ? name_of_sound(calling.by->effect->sounds[calling.which & ~Played::sound]) : std::string_view(),
                calling.start.place.position, std::max(calling.volume, 0.f), std::max(calling.pitch, 0.01f)};
            m_sounds.push_back({calling.deed, begins ? calling.ticket : calling.which, sound.sound, sound.position, sound.volume, sound.pitch,
                calling.start.repeats, calling.whose});
            if (begins && calling.ticket && calling.start.repeats)
            {
                m_carried.emplace(calling.ticket, sound);
                if (Instance* const it = instance_of(calling.whose))
                    it->carries = true;
            }
            else if (known != m_carried.end() && calling.deed == Played::Deed::Ends)
                m_carried.erase(known);
            else if (known != m_carried.end())
            {
                known->second.position = sound.position;
                known->second.volume = sound.volume;
                known->second.pitch = sound.pitch;
            }
            continue;
        }
        if (!begins)
        {
            if (calling.deed == Played::Deed::Ends)
                stop(known->second.child);
            else
                place(known->second.child, calling.start.place, calling.start.velocity);
            continue;
        }
        auto& child = calling.by->children[calling.which];
        const auto& [name, gives] = calling.by->effect->children[calling.which];
        if (!child)
            child = m_find(name);
        if (!child)
            continue;
        const Handle handle = play(child, calling.start);
        for (size_t i = 0; i < gives.size(); ++i)
            set(handle, gives[i], {&calling.given[i], 1});
        if (Instance* const it = calling.ticket ? instance_of(handle) : nullptr)
        {
            it->ticket = calling.ticket;
            it->carrier = calling.whose.index;
            it->carrier_generation = calling.whose.generation;
            m_carried.emplace(calling.ticket, Carried{calling.whose, handle, {}});
            if (Instance* const by = instance_of(calling.whose))
                by->carries = true;
        }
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
    it.is_visible = !it.hidden && (viewer.sees(it.bounds) || (troupe.casts && viewer.sees_shadow(it.bounds)));
    it.unseen = it.is_visible ? 0 : it.unseen + m_moment.dt;
    if (it.paused)
    {
        it.rest();
        return false;
    }
    // One that a particle carries goes on without it when the particle's own effect is gone.
    if (it.ticket && !find({it.carrier, it.carrier_generation}))
        it.stopping = true;

    const float relief = 1 - g_effect_budget->relief * m_pressure * limits.weight;
    const float distance = limits.distance * relief;
    const bool too_far = limits.distance > 0 && it.distance > distance;
    const bool out_of_sight = limits.sleeps_unseen && !it.fresh && it.unseen > limits.unseen;
    const Reaction reaction = too_far ? limits.culled : limits.hidden;
    // One that was told to stop goes out, asleep it never would.
    it.asleep = (too_far || out_of_sight) && reaction == Reaction::Rest && !it.stopping;
    if (it.asleep)
    {
        it.rest();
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
    it.since += dt;
    ++it.skipped;
    if (limits.tick > 0)
        return it.fresh || it.waiting >= limits.tick;
    if (limits.lod && !it.fresh)
    {
        // What is small in the picture or out of it goes on with some of the frames, and waits no longer than the longest tick.
        const float size = it.bounds.least.distance_to(it.bounds.greatest) * viewer.size_at_one / std::max(it.distance, 0.1f);
        const PaceRules& pace = *g_effect_pace;
        const u32 every = !it.is_visible ? pace.unseen_every : size < pace.tiny_size ? pace.tiny_every : size < pace.small_size ? pace.small_every : 1;
        if ((it.skipped + instance) % every && it.waiting < pace.longest_tick)
            return false;
    }
    return true;
}

void Player::tick_fold(Troupe& troupe, const u32 fold, Outcome& outcome)
{
    const auto began = std::chrono::steady_clock::now();
    const PaceRules& pace = *g_effect_pace;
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
        const u32 told = troupe.effect->warm == no_slot ? no_slot : troupe.effect->users[troupe.effect->warm].slot;
        const float warm = !it.fresh ? 0 : told == no_slot ? troupe.limits.warm : troupe.numbers(instance)[told * instance_lanes];
        if (warm > 0)
        {
            times[lane] = std::clamp(u32(std::ceil(warm / troupe.limits.warm_tick)), 1u, pace.warm_ticks);
            dt[lane] = warm / float(times[lane]);
        }
        else if (const float even = troupe.limits.tick; even > 0)
        {
            times[lane] = std::min(u32(it.waiting / even) + u32(it.fresh && it.waiting < even), pace.most_ticks);
            dt[lane] = even;
            it.waiting = it.fresh ? 0 : std::fmod(it.waiting, even);
        }
        else
        {
            times[lane] = std::clamp(u32(std::ceil(it.waiting / pace.longest_tick)), 1u, pace.most_ticks);
            dt[lane] = std::min(it.waiting / float(times[lane]), pace.longest_tick);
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
            live(troupe, fold * instance_lanes + lane, dt[lane], time, outcome);
        }
    }

    for (u32 lane = 0; lane < instance_lanes; ++lane)
    {
        if (!times[lane])
            continue;
        const u32 instance = fold * instance_lanes + lane;
        Instance& it = troupe.instances[instance];
        it.told.clear();
        outcome.particles += it.living;
        if (troupe.is_empty(instance) && troupe.is_over(instance))
        {
            if (it.repeats && !it.stopping)
            {
                it.fresh = true;
                it.empty = 0;
            }
            else
                outcome.over.emplace_back(&troupe, instance);
        }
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
        // The way of the whole frame in the time of the whole frame, for each of the ticks it is lived through in.
        if (const float since = std::exchange(it.since, 0.f); it.follows && since > 0)
            it.velocity.sub(it.place.position, it.before).div(since);
        const InstanceNumbers own{step, it.ticks, it.place.position, it.before, it.velocity, it.place.rotation, it.place.scale, it.distance,
            it.unseen, it.seed, it.between, it.stopping ? ~0u : 0u,
            Fvector().add(it.bounds.least, it.bounds.greatest).mul(0.5f), it.bounds.least.distance_to(it.bounds.greatest) * 0.5f};
        it.before = it.place.position;
        for (const Troupe::Telling& telling : troupe.tellings)
        {
            float* const to = numbers + telling.slot * instance_lanes + lane;
            if (telling.of == Troupe::Telling::Of::Count)
                *to = std::bit_cast<float>(troupe.crowd(instance, telling.emitter).living);
            else if (telling.of == Troupe::Telling::Of::SpawnScale)
                *to = it.spawn_scale;
            else if (telling.of == Troupe::Telling::Of::Exposure)
                *to = m_world ? m_world->exposure(it.place.position) : 1.f;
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

// At which level each page of a crowd goes on. The nearest come first where there is not room for all of them.
void Player::rank(const Troupe::Part& part, Crowd& crowd, const Instance& it) const
{
    const Emitter& emitter = *part.emitter;
    const Levels& levels = emitter.levels;
    std::vector<Herd::Look>& looks = crowd.herd->looks;
    const Fvector eye = emitter.local ? it.place.inner_point(m_moment.viewer.position) : m_moment.viewer.position;

    if (looks.empty())
        return;
    struct Far
    {
        float distance;
        u32 page;
    };
    const ScratchScope scratch;
    ScratchVector<Far> pages(scratch, looks.size());
    for (u32 i = 0; i < looks.size(); ++i)
        pages.push_back({looks[i].box.distance_to(eye), i});
    if (std::ranges::any_of(levels.most, [](const u32 most) { return most != 0; }))
        std::ranges::sort(&pages[0], &pages[0] + pages.size(), {}, &Far::distance);

    std::array<u32, Levels::most_levels> at_level{};
    for (size_t i = 0; i < pages.size(); ++i)
    {
        const auto [distance, number] = pages[i];
        Herd::Look& look = looks[number];
        // It stays at its level until it is well within another one.
        const auto level_at = [&](const float metres) {
            u32 at = 0;
            while (at + 1 < levels.count && metres > levels.ends[at])
                ++at;
            return at;
        };
        u32 level = level_at(distance);
        if (look.lanes && level != look.level)
            level = level < look.level ? level_at(distance * g_crowds->levels_hold.y) : level_at(distance * g_crowds->levels_hold.x);
        while (level + 1 < levels.count && levels.most[level] && at_level[level] + crowd.pages[number].lanes > levels.most[level])
            ++level;
        at_level[level] += crowd.pages[number].lanes;
        look.level = u8(level);
    }
}

// Who of a crowd goes on with this tick.
void Player::look_over(const Troupe::Part& part, Crowd& crowd, const Instance& it, const float dt) const
{
    const Emitter& emitter = *part.emitter;
    const Levels& levels = emitter.levels;
    std::vector<Herd::Look>& looks = crowd.herd->looks;
    looks.resize(crowd.pages.size());
    rank(part, crowd, it);
    for (u32 number = 0; number < looks.size(); ++number)
    {
        Herd::Look& look = looks[number];
        const auto is_seen = [&] {
            Box box = look.box;
            if (emitter.local)
                move_box(box, it.place);
            return m_moment.viewer.sees(box);
        };
        const u32 every = levels.count < 2 ? 1 : levels.every[look.level] * (look.box.is_empty() || is_seen() ? 1 : g_crowds->unseen_times);
        look.goes = look.called || (it.ticks + number) % every == 0;
        look.called = false;
        if (look.goes)
            look.lanes = 0;

        Page& page = crowd.pages[number];
        if (emitter.told.behind != no_slot)
        {
            float* const behind = page.numbers.get() + emitter.told.behind * part.lanes;
            for (u32 lane = 0; lane < page.lanes; ++lane)
                behind[lane] += dt;
        }
        if (emitter.told.level != no_slot && look.goes)
            fill(page.numbers.get() + emitter.told.level * part.lanes, page.lanes, look.level);
    }
}

// All cells of a grid are born at once.
void Player::begin_cells(Troupe& troupe, const u32 instance, const u32 number) const
{
    const Troupe::Part& part = troupe.parts[number];
    const Emitter& emitter = *part.emitter;
    Crowd& crowd = troupe.crowd(instance, number);
    const Holder holder = troupe.instances[instance].holder();
    const ScratchScope scratch;
    float* const born = static_cast<float*>(scratch.take(size_t(std::max(part.births.slots, 1u)) * page_lanes * sizeof(float), 64));
    const auto column = [&](const u32 slot) { return reinterpret_cast<u32*>(born + slot * page_lanes); };
    crowd.cells = std::make_unique<CellsKept>();
    crowd.cells->ground = make_numbers(size_t(emitter.grid->pages()) * part.numbers);
    std::vector<u32> solid;
    if (part.births.in_level != no_slot)
    {
        solid.resize(size_t(emitter.grid->pages()) * 2);
        find_solid(*m_world, emitter, troupe.instances[instance], solid);
    }
    for (u32 page = 0; page < emitter.grid->pages(); ++page)
    {
        for (const u32 slot : {part.births.id, part.births.index})
            for (u32 lane = 0; slot != no_slot && lane < page_lanes; ++lane)
                column(slot)[lane] = page * page_lanes + lane;
        for (const auto& [slot, bits] : {std::pair{part.births.fraction, std::bit_cast<u32>(1.f)}, std::pair{part.births.dt, 0u},
                 std::pair{part.births.count, emitter.most}, std::pair{part.births.group, 0u}})
            if (slot != no_slot)
                std::fill_n(column(slot), page_lanes, bits);
        for (u32 lane = 0; !solid.empty() && lane < page_lanes; ++lane)
            column(part.births.in_level)[lane] = std::bit_cast<u32>(float(solid[page * 2 + lane / 32] >> lane % 32 & 1));
        part.spawn.runner->run({.attributes = born, .instance = troupe.numbers(instance), .constants = part.spawn.constants, .tables = tables::begin(),
            .world = m_world, .holder = &holder, .lanes = page_lanes});
        crowd.pages.add(crowd.cells->ground.get() + size_t(page) * part.numbers);
        crowd.pages.last().lanes = page_lanes;
        std::memcpy(crowd.pages.last().numbers.get(), born, size_t(emitter.particle.slots) * page_lanes * sizeof(float));
    }
    for (u32 slot = 0; slot < emitter.particle.slots; ++slot)
        crowd.cells->columns.push_back(slot);
    crowd.living = emitter.most;
}

// The particles of one instance live through a tick: the older ones first, then who is born in it. An emitter follows the
// other, who tells events before who hears them. Where there are grids all emitters have done this before any stage begins,
// as it is on the video card, and what the stages have told is answered after them.
void Player::live(Troupe& troupe, const u32 instance, const float dt, const u32 time, Outcome& outcome) const
{
    Instance& it = troupe.instances[instance];
    const float* const numbers = troupe.numbers(instance);
    const Holder holder = it.holder();
    it.living = 0;
    const u32 parts = u32(troupe.parts.size());
    const bool has_grids = troupe.effect->has_grids;
    for (u32 number = 0; number < parts && has_grids; ++number)
        if (const Troupe::Part& part = troupe.parts[number]; part.emitter->grid && part.spawn && part.active && !troupe.crowd(instance, number).cells)
            begin_cells(troupe, instance, number);
    const std::vector<Cells> grids = troupe.grids(instance);
    bool is_empty = true;
    const ScratchScope for_all;
    u32* const answered = has_grids ? static_cast<u32*>(for_all.take((troupe.handlers + 1) * sizeof(u32), alignof(u32))) : nullptr;
    for (u32 turn = 0; turn < (has_grids ? parts * 3 : parts); ++turn)
    {
        const u32 number = troupe.order[turn % parts], round = turn / parts;
        const bool are_born = !round, go_on = !has_grids || round == 1, is_last = !has_grids || round == 2;
        const Troupe::Part& part = troupe.parts[number];
        if (!part.spawn || !part.active)
            continue;
        Crowd& crowd = troupe.crowd(instance, number);
        const Emitter& emitter = *part.emitter;
        if (part.tells && are_born)
        {
            if (!crowd.told)
                crowd.told = std::make_unique<Teller>();
            crowd.told->events.resize(emitter.events.size());
            for (EventRows& rows : crowd.told->events)
                rows.clear();
            crowd.told->played.clear();
            crowd.told->tickets = &m_tickets;
        }
        const auto turn_of = [&](const Act& act, float* const attributes, const u32 lanes, Teller* const teller) {
            return Turn{.attributes = attributes, .instance = numbers, .constants = act.constants, .tables = tables::begin(), .world = m_world,
                .teller = teller, .holder = &holder, .grids = grids.empty() ? nullptr : grids.data(), .lanes = lanes};
        };

        const u32 next = crowd.next;
        if (part.is_herd && are_born)
        {
            if (!crowd.herd)
                crowd.herd = std::make_unique<Herd>();
            look_over(part, crowd, it, dt);
        }
        const auto pass = [&](const Act& act, const u32 levels) {
            const auto run = [&](const u32 first, const u32 end, Teller* const teller) {
                for (u32 i = first; i < end; ++i)
                {
                    if (!takes_part(crowd, i, levels))
                        continue;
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
                {
                    teller.events.resize(emitter.events.size());
                    teller.tickets = &m_tickets;
                }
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
        if (part.update && crowd.living && are_born)
            pass(part.update, ~0u);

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
            if (!count || !are_born)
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
            if (it.stopping || round == 1 || (round == 2 && (heard.channel != no_slot || heard.is_late)))
                continue;
            const auto answer_rows = [&](const EventRows& rows, const u32 first = 0) {
                // Its own births may tell more of the same while they are answered: that is not answered in this tick.
                const u32 rows_count = rows.count;
                const Births& births = heard.births;
                u32 lanes = 0;
                const u32 room = emitter.most - std::min(crowd.living, emitter.most);
                answer(it, handler, number, i, first, rows_count, room, [&](const u32 row, const u32 index, const u32 count) {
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
                });
                if (lanes)
                    bear(heard.spawn, lanes);
            };
            if (heard.channel != no_slot)
                each_heard(it, heard.channel, time, answer_rows);
            else if (const Teller* const teller = troupe.crowd(instance, handler.emitter).told.get())
            {
                const EventRows& rows = teller->events[heard.event];
                answer_rows(rows, are_born ? 0 : answered[part.first_handler + i]);
                if (answered)
                    answered[part.first_handler + i] = rows.count;
            }
        }

        if (part.is_herd && (are_born || crowd.next != next))
            gather(part, crowd, it, crowd.next - next);
        for (u32 i = 0; i < part.stages.size() && go_on; ++i)
        {
            const Stage& stage = emitter.stages[i];
            if (stage.once && crowd.cells && crowd.cells->has_ticked)
                continue;
            if (stage.meets == Stage::Meets::Linked)
            {
                link(troupe, instance, number, i);
                continue;
            }
            for (u32 repeat = 0; repeat < stage.repeats && crowd.living; ++repeat)
            {
                if (troupe.effect->turn != no_slot)
                    troupe.numbers(instance)[troupe.effect->turn * instance_lanes] = std::bit_cast<float>(repeat);
                if (stage.meets == Stage::Meets::Near)
                {
                    meet(troupe, instance, number, i);
                    continue;
                }
                // What the cells change they read of one another as it was.
                const u32 slots = emitter.particle.slots;
                if (!stage.turned.empty())
                    xr_parallel_for("Effects: cells", TaskRange<u32>(0, crowd.pages.size(), shared_pages * 4), [&](const TaskRange<u32>& range) {
                        for (u32 page = range.begin(); page < range.end(); ++page)
                            for (const u32 place : stage.turned)
                            {
                                float* const own = crowd.pages[page].numbers.get();
                                std::memcpy(own + (slots + place) * page_lanes, own + emitter.grid->doubled[place] * page_lanes, page_lanes * sizeof(float));
                            }
                    });
                for (const u32 place : stage.turned)
                    crowd.cells->columns[emitter.grid->doubled[place]] = slots + place;
                pass(part.stages[i], stage.levels);
                for (const u32 place : stage.turned)
                    crowd.cells->columns[emitter.grid->doubled[place]] = emitter.grid->doubled[place];
            }
        }
        if (!is_last)
            continue;
        if (crowd.cells)
            crowd.cells->has_ticked = true;
        it.living += crowd.living;
        is_empty &= emitter.grid || !crowd.living;
        if (!part.tells)
            continue;
        for (u32 i = 0; i < part.channels.size(); ++i)
            if (part.channels[i] != no_slot && crowd.told->events[i].count)
                outcome.told.push_back({part.channels[i], crowd.told->events[i], {it.handle, m_slots[it.handle].generation}, number});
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
            outcome.played.push_back({&troupe, {it.handle, m_slots[it.handle].generation}, played.deed, played.which, played.ticket,
                {.place = place, .velocity = velocity, .in_hand = it.in_hand, .repeats = n[11] != 0}, n[10], n[12], {n[13], n[14], n[15], n[16]}});
        }
    }
    // Two emitters may hear one another: what the second one told is answered by the first in the next tick.
    it.awaits = false;
    for (const Troupe::Part& part : troupe.parts)
        for (u32 i = 0; i < part.heard.size() && part.active && !it.stopping; ++i)
            if (part.heard[i].is_late)
                if (const Teller* const teller = troupe.crowd(instance, part.emitter->handlers[i].emitter).told.get())
                    it.awaits |= teller->events[part.heard[i].event].count != 0;
    if (std::ranges::any_of(troupe.effect->emitters, [](const Emitter& emitter) { return emitter.card != nullptr; }))
    {
        if (outcome.card.size() <= time)
            outcome.card.resize(time + 1);
        live_on_card(troupe, instance, dt, time, outcome.card[time]);
        for (u32 number = 0; number < parts; ++number)
            is_empty &= !troupe.parts[number].emitter->card || troupe.parts[number].emitter->grid || !troupe.crowd(instance, number).living;
    }
    it.empty = is_empty ? it.empty + dt : 0;
    ++it.ticks;
    it.fresh = false;
}

// What the video card has to do with the particles that live there.
void Player::live_on_card(Troupe& troupe, const u32 instance, const float dt, const u32 time, card::Work& work) const
{
    Instance& it = troupe.instances[instance];
    card::Ask ask{dt, u32(work.words.size()), scatter(it.seed ^ it.ticks * 0x9e3779b9u), u32(work.wants.size()), 0, !it.stopping};
    const auto put = [&](const auto& record) {
        const size_t at = work.words.size();
        work.words.resize(at + sizeof(record) / sizeof(u32));
        std::memcpy(work.words.data() + at, &record, sizeof(record));
    };
    const float* const numbers = troupe.numbers(instance);
    for (u32 slot = 0; slot < troupe.effect->instance.slots; ++slot)
        put(numbers[slot * instance_lanes]);
    if (troupe.effect->body_points)
        card::put_surface(work.words, it.holder(), troupe.effect->body_points);
    if (troupe.effect->has_grids)
    {
        ask.grids = u32(work.words.size());
        work.words.resize(work.words.size() + troupe.parts.size() * (sizeof(card::GridRow) / sizeof(u32)), no_slot);
    }

    for (u32 number = 0; number < troupe.parts.size(); ++number)
    {
        const Troupe::Part& part = troupe.parts[number];
        const Emitter& emitter = *part.emitter;
        if (!emitter.card || !part.active)
            continue;
        Crowd& crowd = troupe.crowd(instance, number);
        if (!crowd.card)
            crowd.card = std::make_unique<card::Crowd>();
        if (emitter.grid)
        {
            crowd.living = emitter.most;
            it.living += crowd.living;
            if (m_card_goes_on)
            {
                u32 solid = 0;
                if (crowd.card->pieces.empty() && emitter.born.find("spawn.in_level"))
                {
                    solid = u32(work.words.size());
                    work.words.resize(solid + size_t(emitter.grid->pages()) * 2);
                    find_solid(*m_world, emitter, it, std::span(work.words).subspan(solid));
                }
                work.wants.push_back({crowd.card.get(), &emitter, number, 0, 0, solid});
                ++ask.count;
            }
            continue;
        }
        m_keeper.hear(*crowd.card);
        crowd.living = crowd.card->living;
        it.living += crowd.living;
        if (!m_card_goes_on)
            continue;

        card::Want want{crowd.card.get(), &emitter, number, 0, crowd.next, u32(work.words.size())};
        for (const Spawner& spawner : emitter.spawners)
        {
            const s32 asked = s32(troupe.whole(instance, spawner.count));
            want.births += std::min(u32(std::max(asked, 0)), emitter.most - want.births);
            put(card::Spawned{want.births, troupe.number(instance, spawner.first), troupe.number(instance, spawner.every), troupe.whole(instance, spawner.group)});
        }
        crowd.next += want.births;
        u32 heard_births = 0;
        for (u32 i = 0; i < part.heard.size() && !it.stopping; ++i)
        {
            if (part.heard[i].channel == no_slot)
                continue;
            each_heard(it, part.heard[i].channel, time, [&](const EventRows& rows) {
                card::Hearing hearing{u32(work.wants.size()), i, u32(work.words.size()), 0, 0};
                answer(it, emitter.handlers[i], number, i, 0, rows.count, emitter.most, [&](const u32 row, const u32 index, const u32 count) {
                    put(row);
                    put(index | count << 16);
                    ++hearing.count;
                });
                if (!hearing.count)
                    return;
                hearing.rows = u32(work.words.size());
                for (u32 i_number = 0; i_number < rows.count * rows.width; ++i_number)
                    put(rows.numbers[i_number]);
                work.heard.push_back(hearing);
                heard_births += hearing.count;
            });
        }
        if (!crowd.living && !want.births && emitter.handlers.empty())
            continue;
        crowd.living += want.births + heard_births;
        it.living += want.births + heard_births;
        work.wants.push_back(want);
        ++ask.count;
    }
    if (ask.count)
        work.asks.push_back(ask);
    else
        work.words.resize(ask.numbers);
}

// Each particle meets every other one that may be near, as all of them were before the stage. The pages themselves say who
// is near: those of a crowd lie side by side in the world.
void Player::meet(Troupe& troupe, const u32 instance, const u32 number, const u32 stage_number) const
{
    const Troupe::Part& part = troupe.parts[number];
    const Emitter& emitter = *part.emitter;
    const Stage& stage = emitter.stages[stage_number];
    const Act& act = part.stages[stage_number];
    Crowd& crowd = troupe.crowd(instance, number);
    const Troupe::Part& part_of_others = troupe.parts[stage.of];
    const std::array<Kept, 3>& their_place = part_of_others.emitter->place;
    const Crowd& theirs = troupe.crowd(instance, stage.of);
    const bool is_own = stage.of == number;
    if (!crowd.living || theirs.living < (is_own ? 2u : 1u))
        return;

    struct Side
    {
        Box box;
        u32 page;
    };
    constexpr u32 block = instance_lanes; // of the lanes of a page
    struct Others
    {
        Box box;
        const float* numbers;
        u32 lanes, page;
    };
    const u32 count = crowd.pages.size(), count_of_others = theirs.pages.size(), lanes_of_others = part_of_others.lanes;
    const bool by_place = stage.within > 0 && emitter.place[0].slot != no_slot && their_place[0].slot != no_slot;
    const Fvector around{stage.within, stage.within, stage.within};
    const ScratchScope scratch;
    const auto box_of = [by_place](const Crowd& of, const std::array<Kept, 3>& place, const u32 lanes, const u32 i) {
        const Page& page = of.pages[i];
        if (of.herd && i < of.herd->looks.size() && of.herd->looks[i].lanes == page.lanes)
            return of.herd->looks[i].box;
        Box box;
        const auto column = [&](const u32 axis) { return page.numbers.get() + place[axis].slot * lanes; };
        if (by_place)
            simd::effects_columns->widen(column(0), column(1), column(2), page.lanes, &box.least.x);
        return box;
    };
    ScratchVector<Box> boxes(scratch, count_of_others);
    for (u32 i = 0; i < count_of_others; ++i)
        boxes.push_back(box_of(theirs, their_place, lanes_of_others, i));
    ScratchVector<Side> sides(scratch, count);
    Box everywhere;
    for (u32 i = 0; i < count; ++i)
    {
        if (!takes_part(crowd, i, stage.levels))
            continue;
        const Box box = is_own ? boxes[i] : box_of(crowd, emitter.place, part.lanes, i);
        const Side& side = sides.emplace_back(Side{{Fvector().sub(box.least, around), Fvector().add(box.greatest, around)}, i});
        everywhere.add(side.box);
    }
    if (sides.empty())
        return;

    // The numbers of another particle: the row of a page they are read from and the slot they are told in.
    u32 width = 0;
    for (const Stage::Told& told : stage.others)
        width += told.width;
    u32* const from = static_cast<u32*>(scratch.take((width * 2 + 3) * sizeof(u32), 64));
    u32* const to = from + width;
    u32* const place = to + width;
    u32 row = 0;
    for (const Stage::Told& told : stage.others)
        for (u32 i = 0; i < told.width; ++i, ++row)
        {
            from[row] = told.from + i;
            to[row] = (told.to + i) * instance_lanes;
        }
    u32 told_place[3]{};
    for (u32 axis = 0; axis < 3; ++axis)
    {
        place[axis] = their_place[axis].slot;
        for (u32 k = 0; k < width; ++k)
            if (from[k] == place[axis])
                told_place[axis] = to[k];
    }

    ScratchVector<Others> others(scratch, count_of_others);
    for (u32 i = 0; i < count_of_others; ++i)
        if (!by_place || boxes[i].touches(everywhere))
            others.push_back({boxes[i], theirs.pages[i].numbers.get(), theirs.pages[i].lanes, i});
    if (others.empty())
        return;
    // What the stage changes itself is read from a copy.
    if (part.stages_change_others[stage_number])
    {
        const u32 rows = width + (by_place ? 3 : 0);
        float* const copies = static_cast<float*>(scratch.take(size_t(rows) * part.lanes * others.size() * sizeof(float), 64));
        for (size_t i = 0; i < others.size(); ++i)
        {
            float* const copy = copies + i * rows * part.lanes;
            for (u32 k = 0; k < rows; ++k)
                std::memcpy(copy + k * part.lanes, others[i].numbers + (k < width ? from[k] : place[k - width]) * part.lanes, others[i].lanes * sizeof(float));
            others[i].numbers = copy;
        }
        for (u32 k = 0; k < width; ++k)
            from[k] = k;
        for (u32 axis = 0; axis < 3; ++axis)
            place[axis] = width + axis;
    }
    // Those that follow one another are near one another: most are passed over by the sixteen.
    constexpr size_t together = 16;
    ScratchVector<Box> groups(scratch, (others.size() + together - 1) / together);
    for (size_t i = 0; i < others.size(); ++i)
    {
        if (i % together == 0)
            groups.emplace_back();
        groups.back().add(others[i].box);
    }

    const size_t of_instance = size_t(troupe.effect->instance.slots) * instance_lanes;
    xr_parallel_for("Effects: pairs", TaskRange<size_t>(0, sides.size(), std::max<size_t>(64 / others.size(), 1)), [&](const TaskRange<size_t>& range) {
        const ScratchScope own_scratch;
        // Every lane is told of one of its own: what is the instance's stands in the first.
        float* const numbers = static_cast<float*>(own_scratch.take(of_instance * sizeof(float), 64));
        const float* const mine = troupe.numbers(instance);
        for (size_t row = 0; row < of_instance; row += instance_lanes)
            numbers[row] = mine[row];
        ScratchVector<u32> near(own_scratch, others.size());
        for (size_t at = range.begin(); at < range.end(); ++at)
        {
            const Side& side = sides[at];
            Page& page = crowd.pages[side.page];
            while (near.size())
                near.pop_back();
            for (size_t group = 0; group < groups.size(); ++group)
                if (!by_place || groups[group].touches(side.box))
                    for (size_t i = group * together; i < std::min(others.size(), (group + 1) * together); ++i)
                        if (!by_place || others[i].box.touches(side.box))
                            near.push_back(u32(i));
            // Each of eight goes from one that is near it to the next, all of them at once.
            const ScratchScope of_side;
            const size_t room = near.size() * lanes_of_others;
            const float** const met = static_cast<const float**>(of_side.take(room * block * sizeof(float*), 64));
            for (u32 first = 0; first < page.lanes; first += block)
            {
                const Turn turn{.attributes = page.numbers.get() + first, .instance = numbers, .constants = act.constants, .tables = tables::begin(),
                    .world = m_world, .lanes = std::min(block, page.lanes - first)};
                const auto column = [&](const u32 axis) { return turn.attributes + emitter.place[axis].slot * part.lanes; };
                Box box;
                if (by_place)
                {
                    simd::effects_columns->widen(column(0), column(1), column(2), turn.lanes, &box.least.x);
                    box.least.sub(around);
                    box.greatest.add(around);
                }
                u32 counts[block]{};
                for (const u32 which : near)
                {
                    const Others& other = others[which];
                    if (by_place && !other.box.touches(box))
                        continue;
                    u64 found[block];
                    if (by_place)
                    {
                        const float* const here[]{column(0), column(1), column(2)};
                        const float* const there[]{other.numbers + place[0] * lanes_of_others, other.numbers + place[1] * lanes_of_others,
                            other.numbers + place[2] * lanes_of_others};
                        simd::effects_columns->reached(here, turn.lanes, there, other.lanes, stage.within * 1.0001f, found);
                    }
                    else
                        std::fill_n(found, turn.lanes, ~0ull >> (64 - other.lanes));
                    for (u32 lane = 0; lane < turn.lanes; ++lane)
                    {
                        u64 those = found[lane];
                        if (is_own && other.page == side.page)
                            those &= ~(1ull << (first + lane));
                        for (; those; those &= those - 1)
                            met[lane * room + counts[lane]++] = other.numbers + std::countr_zero(those);
                    }
                }
                const u32 most = *std::ranges::max_element(counts);
                for (u32 turn_of_them = 0; turn_of_them < most; ++turn_of_them)
                {
                    for (u32 lane = 0; lane < block; ++lane)
                        if (turn_of_them < counts[lane])
                        {
                            const float* const its = met[lane * room + turn_of_them];
                            for (u32 k = 0; k < width; ++k)
                                numbers[to[k] + lane] = its[from[k] * lanes_of_others];
                        }
                        else if (turn_of_them == counts[lane] && by_place)
                            for (const u32 row : told_place) // who has met all of his meets nobody more
                                numbers[row + lane] = beyond;
                    act.runner->run(turn);
                }
            }
        }
    });
}

// Each particle meets those whose numbers it keeps, all links of it one after the other and all others as they were before
// the stage.
void Player::link(Troupe& troupe, const u32 instance, const u32 number, const u32 stage_number) const
{
    const Troupe::Part& part = troupe.parts[number];
    const Stage& stage = part.emitter->stages[stage_number];
    const Act& act = part.stages[stage_number];
    Crowd& crowd = troupe.crowd(instance, number);
    const Troupe::Part& part_of_others = troupe.parts[stage.of];
    const Crowd& theirs = troupe.crowd(instance, stage.of);
    const u32 id = part_of_others.emitter->told.id, lanes_of_others = part_of_others.lanes;
    if (!crowd.living || !theirs.living || id == no_slot)
        return;

    // Where each number is. Those who were born one after another have places side by side.
    const ScratchScope scratch;
    const auto word = [](const float& number_of) { return std::bit_cast<u32>(number_of); };
    const u32 places_count = std::bit_ceil(theirs.pages.size() * lanes_of_others * 2), none = ~0u;
    u32* const places = static_cast<u32*>(scratch.take(places_count * sizeof(u32), 64));
    std::fill_n(places, places_count, none);
    const auto id_at = [&](const u32 place) { return word(theirs.pages[place / page_lanes].numbers[id * lanes_of_others + place % page_lanes]); };
    for (u32 i = 0; i < theirs.pages.size(); ++i)
        for (u32 lane = 0; lane < theirs.pages[i].lanes; ++lane)
        {
            const u32 place = i * page_lanes + lane;
            u32 at = id_at(place) & (places_count - 1);
            while (places[at] != none)
                at = (at + 1) & (places_count - 1);
            places[at] = place;
        }
    const auto place_of = [&](const u32 whose) {
        for (u32 at = whose & (places_count - 1); places[at] != none; at = (at + 1) & (places_count - 1))
            if (id_at(places[at]) == whose)
                return places[at];
        return none;
    };

    // The others' numbers: their own, or a copy of what the stage itself changes.
    u32 width = 0;
    for (const Stage::Told& told : stage.others)
        width += told.width;
    const bool copied = part.stages_change_others[stage_number];
    float* const copies = copied ? static_cast<float*>(scratch.take(size_t(width) * lanes_of_others * theirs.pages.size() * sizeof(float), 64)) : nullptr;
    const u32 slots = part.emitter->particle.slots;
    u32 whole = slots + 1;
    for (const Stage::Told& told : stage.others)
        whole = std::max(whole, told.to + told.width);
    whole = std::max(whole, stage.met == no_slot ? 0 : stage.met + 1);
    const Holder holder = troupe.instances[instance].holder();
    for (u32 repeat = 0; repeat < stage.repeats; ++repeat)
    {
        for (u32 i = 0; copied && i < theirs.pages.size(); ++i)
        {
            float* to = copies + size_t(i) * width * lanes_of_others;
            for (const Stage::Told& told : stage.others)
                for (u32 k = 0; k < told.width; ++k, to += lanes_of_others)
                    std::memcpy(to, &theirs.pages[i].numbers[(told.from + k) * lanes_of_others], theirs.pages[i].lanes * sizeof(float));
        }
        xr_parallel_for("Effects: links", TaskRange<u32>(0, crowd.pages.size(), shared_pages), [&](const TaskRange<u32>& range) {
            const ScratchScope own_scratch;
            float* const numbers = static_cast<float*>(own_scratch.take(size_t(whole) * part.lanes * sizeof(float), 64));
            for (u32 i = range.begin(); i < range.end(); ++i)
            {
                Page& page = crowd.pages[i];
                if (!takes_part(crowd, i, stage.levels))
                    continue;
                std::memcpy(numbers, page.numbers.get(), size_t(slots) * part.lanes * sizeof(float));
                for (const Kept& to_whom : stage.links)
                {
                    bool any = false;
                    for (u32 lane = 0; lane < page.lanes; ++lane)
                    {
                        const u32 place = place_of(to_whom.slot == no_slot ? to_whom.bits : word(page.numbers[to_whom.slot * part.lanes + lane]));
                        any |= place != none;
                        if (stage.met != no_slot)
                            numbers[stage.met * part.lanes + lane] = std::bit_cast<float>(place != none ? ~0u : 0u);
                        const Page* const its = place == none ? nullptr : &theirs.pages[place / page_lanes];
                        const float* from = copied && its ? copies + size_t(place / page_lanes) * width * lanes_of_others : nullptr;
                        for (const Stage::Told& told : stage.others)
                            for (u32 k = 0; k < told.width; ++k)
                            {
                                float value = 0;
                                if (its)
                                    value = copied ? from[place % page_lanes] : its->numbers[(told.from + k) * lanes_of_others + place % page_lanes];
                                if (from)
                                    from += lanes_of_others;
                                numbers[(told.to + k) * part.lanes + lane] = value;
                            }
                    }
                    if (any)
                        act.runner->run({.attributes = numbers, .instance = troupe.numbers(instance), .constants = act.constants, .tables = tables::begin(),
                            .world = m_world, .holder = &holder, .lanes = page.lanes});
                }
                for (const Recipe::Write& write : stage.program->writes)
                    std::memcpy(page.numbers.get() + write.slot * part.lanes, numbers + write.slot * part.lanes, page.lanes * sizeof(float));
            }
        });
    }
}

// Who walks about ends up in the page of others who are far away, and who is born comes in as he may: now and then all are
// put in order.
void Player::gather(const Troupe::Part& part, Crowd& crowd, const Instance& it, const u32 born) const
{
    const CrowdRules& rules = *g_crowds;
    Herd& herd = *crowd.herd;
    herd.fresh += born;
    // Pages that go on at different times are mixed seldom: whoever changes his page lives through another time.
    const bool is_mixed = it.ticks % (part.emitter->levels.count < 2 ? rules.gathered_every : rules.gathered_every_levels) == 0 &&
        herd.spread > herd.spread_sorted * rules.spread;
    if (crowd.pages.size() < 2 || !(is_mixed || herd.fresh * rules.fresh_part > crowd.living))
        return;
    Herd::sort(crowd, part.emitter->particle, part.emitter->place, part.lanes, part.numbers);
    herd.fresh = 0;
    Box whole;
    measure_herd(part, crowd, whole);
    herd.spread_sorted = herd.spread;
    // The stages of this tick are for those whose page would have gone on with it in any case.
    rank(part, crowd, it);
    for (Herd::Look& look : herd.looks)
        if (look.goes = look.called || part.emitter->levels.count < 2 || part.emitter->levels.every[look.level] == 1; look.goes)
            look.lanes = 0;
}

// The boxes of the pages of a crowd. One that waits for its tick is where its particles may have gone until then.
void Player::measure_herd(const Troupe::Part& part, Crowd& crowd, Box& whole) const
{
    const float slowest = 1 / g_crowds->slowest; // a frame that is still reckoned with
    const Emitter& emitter = *part.emitter;
    Herd& herd = *crowd.herd;
    herd.looks.resize(crowd.pages.size());
    herd.spread = 0;
    for (u32 i = 0; i < crowd.pages.size(); ++i)
    {
        const Page& page = crowd.pages[i];
        Herd::Look& look = herd.looks[i];
        if (look.lanes != page.lanes)
        {
            const auto measured = [&](const std::array<Kept, 3>& kept) {
                Box box;
                const auto column = [&](const u32 axis) { return page.numbers.get() + kept[axis].slot * part.lanes; };
                simd::effects_columns->widen(column(0), column(1), column(2), page.lanes, &box.least.x);
                return box;
            };
            look.lanes = page.lanes;
            look.box = measured(emitter.place);
            if (emitter.velocity[0].slot != no_slot)
            {
                const float ahead = slowest * 2 * float(emitter.levels.every[look.level]);
                const Box speed = measured(emitter.velocity);
                look.box.least.mad(Fvector(speed.least).min(Fvector{0, 0, 0}), ahead);
                look.box.greatest.mad(Fvector(speed.greatest).max(Fvector{0, 0, 0}), ahead);
            }
        }
        whole.least.min(look.box.least);
        whole.greatest.max(look.box.greatest);
        const Fvector size = Fvector().sub(look.box.greatest, look.box.least);
        herd.spread += size.x + size.y + size.z;
    }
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
        Crowd& crowd = troupe.crowd(instance, number);
        if (!crowd.living)
            continue;
        if (emitter.grid)
        {
            const GridBox box = box_of(emitter, it);
            crowd.bounds = {};
            for (u32 corner = 0; corner < 8; ++corner)
            {
                Fvector at = box.corner;
                for (const auto& [bit, edge] : {std::pair{1u, &box.x}, std::pair{2u, &box.y}, std::pair{4u, &box.z}})
                    if (corner & bit)
                        at.add(*edge);
                crowd.bounds.least.min(at);
                crowd.bounds.greatest.max(at);
            }
            const float around = std::max(part.reach, 0.f) + troupe.limits.margin;
            crowd.bounds.least.sub(Fvector{around, around, around});
            crowd.bounds.greatest.add(Fvector{around, around, around});
            whole.least.min(crowd.bounds.least);
            whole.greatest.max(crowd.bounds.greatest);
            continue;
        }
        if (crowd.card && emitter.has_place)
        {
            // What the card has told is some frames old, and at first it has told nothing.
            const bool is_given = part.reach >= 0;
            const Fvector at = emitter.local ? Fvector{0, 0, 0} : it.place.position;
            crowd.bounds = {at, at};
            float reach = troupe.limits.margin;
            if (crowd.card->is_measured && !is_given)
            {
                crowd.bounds.least.min(crowd.card->least);
                crowd.bounds.greatest.max(crowd.card->greatest);
                reach += g_card_crowds->late * crowd.bounds.least.distance_to(crowd.bounds.greatest);
            }
            else
                reach += is_given ? part.reach : g_card_crowds->reach;
            if (emitter.local)
                move_box(crowd.bounds, it.place);
            crowd.bounds.least.sub(Fvector{reach, reach, reach});
            crowd.bounds.greatest.add(Fvector{reach, reach, reach});
            whole.least.min(crowd.bounds.least);
            whole.greatest.max(crowd.bounds.greatest);
            continue;
        }
        if (part.reach >= 0)
        {
            if (Box pages; crowd.herd)
                measure_herd(part, crowd, pages);
            const Fvector around{part.reach, part.reach, part.reach};
            crowd.bounds = {Fvector().sub(it.place.position, around), Fvector().add(it.place.position, around)};
            whole.least.min(crowd.bounds.least);
            whole.greatest.max(crowd.bounds.greatest);
            continue;
        }
        const auto constant = [](const Kept& kept) { return std::bit_cast<float>(kept.bits); };
        Box box;
        float reach = 0;
        const bool still = emitter.place[0].slot == no_slot;
        if (still)
        {
            const bool is_here = !emitter.has_place && !emitter.local;
            box.least = is_here ? it.place.position : Fvector{constant(emitter.place[0]), constant(emitter.place[1]), constant(emitter.place[2])};
            box.greatest = box.least;
        }
        for (u32 i = 0; i < crowd.pages.size(); ++i)
        {
            const Page& page = crowd.pages[i];
            const auto column = [&](const Kept& kept) { return page.numbers.get() + kept.slot * part.lanes; };
            if (!still && !crowd.herd)
                simd::effects_columns->widen(column(emitter.place[0]), column(emitter.place[1]), column(emitter.place[2]), page.lanes, &box.least.x);
        }
        if (crowd.herd)
            measure_herd(part, crowd, box);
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
        reach += troupe.limits.margin;
        if (crowd.herd)
            crowd.herd->reach = reach;
        const Fvector around{reach, reach, reach};
        crowd.bounds = {box.least.sub(around), box.greatest.add(around)};
        whole.least.min(crowd.bounds.least);
        whole.greatest.max(crowd.bounds.greatest);
    }
    const Fvector margin{troupe.limits.margin, troupe.limits.margin, troupe.limits.margin};
    it.bounds = whole.is_empty() ? Box{Fvector().sub(it.place.position, margin), Fvector().add(it.place.position, margin)} : whole;
}
} // namespace effects
