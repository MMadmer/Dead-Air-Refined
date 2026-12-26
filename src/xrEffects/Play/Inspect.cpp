// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Inspect.h"

#include "Troupe.h"

#include <algorithm>
#include <bit>
#include <limits>

namespace effects
{
namespace
{
template <typename See>
void for_instances(const Troupe& troupe, const See& see)
{
    for (u32 i = 0; i < troupe.instances.size(); ++i)
        if (troupe.folds[i / instance_lanes].living >> i % instance_lanes & 1)
            see(i, troupe.instances[i]);
}

float number_of(const Kind kind, const float value)
{
    switch (kind)
    {
    case Kind::Int: return float(std::bit_cast<s32>(value));
    case Kind::Truth: return std::bit_cast<u32>(value) ? 1.f : 0.f;
    default: return value;
    }
}
} // namespace

std::vector<Standing> Inspector::standings() const
{
    std::vector<Standing> all;
    for (const auto& troupe : m_player.m_troupes)
    {
        if (!troupe->playing)
            continue;
        Standing one{.name = troupe->effect->name, .milliseconds = troupe->usual_cost};
        for_instances(*troupe, [&](const u32 number, const Instance& it) {
            ++one.instances;
            one.visible += it.is_visible;
            one.asleep += it.asleep;
            one.particles += it.living;
            for (u32 part = 0; part < troupe->parts.size(); ++part)
                if (const Crowd& crowd = troupe->crowds[number * troupe->parts.size() + part]; crowd.card)
                    one.on_card += crowd.living;
        });
        all.push_back(one);
    }
    std::ranges::sort(all, std::greater(), &Standing::milliseconds);
    return all;
}

std::vector<InstanceView> Inspector::instances(const std::string_view effect) const
{
    std::vector<InstanceView> all;
    for (const auto& troupe : m_player.m_troupes)
    {
        if (!troupe->playing || troupe->effect->name != effect)
            continue;
        for_instances(*troupe, [&](const u32 number, const Instance& it) {
            InstanceView& view = all.emplace_back(InstanceView{{it.handle, m_player.m_slots[it.handle].generation}, it.place, it.bounds,
                it.distance, it.is_visible, it.asleep, it.stopping, {}});
            for (u32 part = 0; part < troupe->parts.size(); ++part)
            {
                const Crowd& crowd = troupe->crowds[number * troupe->parts.size() + part];
                const Emitter& emitter = *troupe->parts[part].emitter;
                view.emitters.push_back({emitter.name, crowd.card != nullptr, crowd.living, crowd.next, emitter.most});
            }
        });
    }
    std::ranges::sort(all, {}, &InstanceView::distance);
    return all;
}

std::vector<AttributeView> Inspector::attributes(const Handle handle, const u32 emitter) const
{
    std::vector<AttributeView> all;
    const Player::Slot* const slot = m_player.find(handle);
    if (!slot || emitter >= slot->troupe->parts.size())
        return all;
    const Troupe& troupe = *slot->troupe;
    const Troupe::Part& part = troupe.parts[emitter];
    const Crowd& crowd = troupe.crowds[slot->instance * troupe.parts.size() + emitter];
    if (crowd.card || !crowd.living)
        return all;
    for (const Layout::Entry& entry : part.emitter->particle.entries)
    {
        AttributeView& view = all.emplace_back(AttributeView{entry.name, entry.type});
        for (u32 cell = 0; cell < entry.type.width; ++cell)
        {
            float least = std::numeric_limits<float>::max(), greatest = -least;
            double sum = 0;
            for (u32 page = 0; page < crowd.pages.size(); ++page)
            {
                const float* const column = crowd.pages[page].numbers.get() + (entry.slot + cell) * part.lanes;
                for (u32 lane = 0; lane < crowd.pages[page].lanes; ++lane)
                {
                    const float value = number_of(entry.type.kind, column[lane]);
                    least = std::min(least, value);
                    greatest = std::max(greatest, value);
                    sum += value;
                }
            }
            view.least[cell] = least;
            view.greatest[cell] = greatest;
            view.mean[cell] = float(sum / crowd.living);
        }
    }
    return all;
}
} // namespace effects
