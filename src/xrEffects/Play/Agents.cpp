// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Player.h"

#include <algorithm>
#include <bit>

namespace effects
{
namespace
{
// What a local emitter calls a place of the world.
Fvector as_seen_by(const Emitter& emitter, const Instance& it, const Fvector& place)
{
    return emitter.local ? it.place.inner_point(place) : place;
}

// The lanes of a page whose particles are within a radius of a place.
template <typename Visit>
void each_near(const Emitter& emitter, const Page& page, const u32 stride, const Fvector& place, const float radius, Visit&& visit)
{
    const auto number = [&](const u32 axis, const u32 lane) {
        const Kept& kept = emitter.place[axis];
        return kept.slot == no_slot ? std::bit_cast<float>(kept.bits) : page.numbers[kept.slot * stride + lane];
    };
    for (u32 lane = 0; lane < page.lanes; ++lane)
        if (Fvector{number(0, lane), number(1, lane), number(2, lane)}.distance_to_sqr(place) <= radius * radius)
            visit(lane);
}

bool may_reach(const Crowd& crowd, const u32 page, const Fvector& place, const float radius)
{
    return !crowd.herd || page >= crowd.herd->looks.size() || crowd.herd->looks[page].box.distance_to(place) <= radius;
}

// What an attribute goes by in the layout: "position" and "particle.position" are the same.
const Layout::Entry* entry_of(const Layout& layout, const std::string_view name)
{
    if (const Layout::Entry* const entry = layout.find(name))
        return entry;
    return layout.find("particle." + std::string(name));
}
} // namespace

u32 Player::emitter_of(const Handle handle, const std::string_view name) const
{
    const Slot* const slot = find(handle);
    if (!slot)
        return no_slot;
    const auto& emitters = slot->troupe->effect->emitters;
    const auto found = std::ranges::find(emitters, name, &Emitter::name);
    return found == emitters.end() || found->card ? no_slot : u32(found - emitters.begin());
}

std::optional<Player::Spot> Player::spot_of(const Agent& agent) const
{
    const Slot* const slot = find(agent.effect);
    if (!slot || agent.emitter >= slot->troupe->parts.size())
        return {};
    Troupe& troupe = *slot->troupe;
    const Troupe::Part& part = troupe.parts[agent.emitter];
    Crowd& crowd = troupe.crowd(slot->instance, agent.emitter);
    const u32 ids = part.emitter->told.id;
    if (ids == no_slot || crowd.card)
        return {};
    for (u32 i = 0; i < crowd.pages.size(); ++i)
    {
        const u32* const begin = reinterpret_cast<const u32*>(crowd.pages[i].numbers.get() + ids * part.lanes);
        const u32* const end = begin + crowd.pages[i].lanes;
        if (const u32* const found = std::find(begin, end, agent.id); found != end)
            return Spot{&troupe, &part, &crowd, i, u32(found - begin)};
    }
    return {};
}

void Player::call(const Spot& spot, const u32 signal, const Fvector& place, const float power) const
{
    const Emitter::Told& told = spot.part->emitter->told;
    float* const numbers = spot.crowd->pages[spot.page].numbers.get();
    const auto cell = [&](const u32 slot) -> float& { return numbers[slot * spot.part->lanes + spot.lane]; };
    cell(told.signals) = std::bit_cast<float>(std::bit_cast<u32>(cell(told.signals)) | 1u << signal);
    if (told.signal_place != no_slot)
        for (u32 axis = 0; axis < 3; ++axis)
            cell(told.signal_place + axis) = place[axis];
    if (told.signal_power != no_slot)
        cell(told.signal_power) = power;
    // Whoever is called does not wait for the turn of the page.
    if (spot.crowd->herd && spot.page < spot.crowd->herd->looks.size())
        spot.crowd->herd->looks[spot.page].called = true;
}

u32 Player::call(const Handle handle, const u32 emitter, const std::string_view signal, const Fvector& place, const float radius, const float power)
{
    const Slot* const slot = find(handle);
    if (!slot || emitter >= slot->troupe->parts.size())
        return 0;
    Troupe& troupe = *slot->troupe;
    const Troupe::Part& part = troupe.parts[emitter];
    const auto& signals = part.emitter->signals;
    const auto known = std::ranges::find(signals, signal);
    Crowd& crowd = troupe.crowd(slot->instance, emitter);
    if (known == signals.end() || part.emitter->told.signals == no_slot)
        return 0;
    const u32 number = u32(known - signals.begin());
    const Fvector at = as_seen_by(*part.emitter, troupe.instances[slot->instance], place);
    u32 heard = 0;
    for (u32 i = 0; i < crowd.pages.size(); ++i)
    {
        const auto tell_lane = [&](const u32 lane) {
            call(Spot{&troupe, &part, &crowd, i, lane}, number, at, power);
            ++heard;
        };
        if (radius <= 0)
            for (u32 lane = 0; lane < crowd.pages[i].lanes; ++lane)
                tell_lane(lane);
        else if (may_reach(crowd, i, at, radius))
            each_near(*part.emitter, crowd.pages[i], part.lanes, at, radius, tell_lane);
    }
    return heard;
}

bool Player::call(const Agent& agent, const std::string_view signal, const Fvector& place, const float power)
{
    const auto spot = spot_of(agent);
    if (!spot || spot->part->emitter->told.signals == no_slot)
        return false;
    const auto& signals = spot->part->emitter->signals;
    const auto known = std::ranges::find(signals, signal);
    if (known == signals.end())
        return false;
    call(*spot, u32(known - signals.begin()), as_seen_by(*spot->part->emitter, *instance_of(agent.effect), place), power);
    return true;
}

std::vector<u32> Player::agents_near(const Handle handle, const u32 emitter, const Fvector& place, const float radius) const
{
    std::vector<u32> all;
    const Slot* const slot = find(handle);
    if (!slot || emitter >= slot->troupe->parts.size())
        return all;
    Troupe& troupe = *slot->troupe;
    const Troupe::Part& part = troupe.parts[emitter];
    const Crowd& crowd = troupe.crowd(slot->instance, emitter);
    const u32 ids = part.emitter->told.id;
    if (ids == no_slot)
        return all;
    const Fvector at = as_seen_by(*part.emitter, troupe.instances[slot->instance], place);
    for (u32 i = 0; i < crowd.pages.size(); ++i)
        if (may_reach(crowd, i, at, radius))
            each_near(*part.emitter, crowd.pages[i], part.lanes, at, radius,
                [&](const u32 lane) { all.push_back(std::bit_cast<u32>(crowd.pages[i].numbers[ids * part.lanes + lane])); });
    return all;
}

std::optional<std::array<float, 4>> Player::get(const Agent& agent, const std::string_view name) const
{
    const auto spot = spot_of(agent);
    const Layout::Entry* const entry = spot ? entry_of(spot->part->emitter->particle, name) : nullptr;
    if (!entry)
        return {};
    std::array<float, 4> value{};
    for (u32 i = 0; i < entry->type.width; ++i)
    {
        const float bits = spot->crowd->pages[spot->page].numbers[(entry->slot + i) * spot->part->lanes + spot->lane];
        value[i] = entry->type.kind == Kind::Float ? bits
            : entry->type.kind == Kind::Int        ? float(std::bit_cast<s32>(bits))
                                                   : float(std::bit_cast<u32>(bits) != 0);
    }
    return value;
}

std::optional<Type> Player::type_of(const Agent& agent, const std::string_view name) const
{
    const Slot* const slot = find(agent.effect);
    const Layout::Entry* const entry =
        slot && agent.emitter < slot->troupe->parts.size() ? entry_of(slot->troupe->parts[agent.emitter].emitter->particle, name) : nullptr;
    return entry ? std::optional(entry->type) : std::nullopt;
}

bool Player::set(const Agent& agent, const std::string_view name, const std::span<const float> value)
{
    const auto spot = spot_of(agent);
    const Layout::Entry* const entry = spot ? entry_of(spot->part->emitter->particle, name) : nullptr;
    if (!entry || value.size() != entry->type.width)
        return false;
    for (u32 i = 0; i < entry->type.width; ++i)
        spot->crowd->pages[spot->page].numbers[(entry->slot + i) * spot->part->lanes + spot->lane] = entry->type.kind == Kind::Float ? value[i]
            : entry->type.kind == Kind::Int ? std::bit_cast<float>(s32(value[i]))
                                            : std::bit_cast<float>(value[i] != 0 ? ~0u : 0u);
    // It may have been put somewhere else.
    if (spot->crowd->herd && spot->page < spot->crowd->herd->looks.size())
    {
        Herd::Look& look = spot->crowd->herd->looks[spot->page];
        look.lanes = 0;
        if (entry->slot == spot->part->emitter->place[0].slot)
            look.box.add(Fvector{value[0], value[1], value[2]});
    }
    return true;
}

bool Player::remove(const Agent& agent)
{
    const auto spot = spot_of(agent);
    if (!spot)
        return false;
    Pages& pages = spot->crowd->pages;
    Page& page = pages[spot->page];
    Page& last = pages.last();
    for (u32 slot = 0; slot < spot->part->emitter->particle.slots; ++slot)
        page.numbers[slot * spot->part->lanes + spot->lane] = last.numbers[slot * spot->part->lanes + last.lanes - 1];
    if (!--last.lanes)
        pages.drop_last();
    --spot->crowd->living;
    --instance_of(agent.effect)->living;
    // The last one has taken its place.
    if (Herd* const herd = spot->crowd->herd.get(); herd && !herd->looks.empty())
    {
        if (spot->page < herd->looks.size())
        {
            herd->looks[spot->page].box.add(herd->looks.back().box);
            herd->looks[spot->page].lanes = 0;
        }
        herd->looks.back().lanes = 0;
        herd->looks.resize(std::min<size_t>(herd->looks.size(), pages.size()));
    }
    return true;
}
} // namespace effects
