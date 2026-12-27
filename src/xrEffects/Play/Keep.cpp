// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// An effect as it stands, written into bytes for a save and made again from them. Its numbers go by their names: an effect
// whose file has changed since takes what it still knows, and what is new in it is as it is before anything is written there.
#include "stdafx.h"
#include "Player.h"

#include <bit>
#include <cstring>
#include <unordered_map>

namespace effects
{
namespace
{
constexpr u32 mark = 'g' | 'z' << 8 | 'f' << 16 | 'x' << 24, version = 1;
constexpr u32 longest_name = 256;
constexpr u32 deepest = 8; // of effects that particles of effects carry

class Writer
{
    std::vector<u8>& m_bytes;

public:
    explicit Writer(std::vector<u8>& bytes) : m_bytes(bytes) {}
    template <typename Value>
        requires std::is_trivially_copyable_v<Value>
    void put(const Value& value)
    {
        const u8* const begin = reinterpret_cast<const u8*>(&value);
        m_bytes.insert(m_bytes.end(), begin, begin + sizeof(Value));
    }
    void put(const std::string_view text)
    {
        put(u32(text.size()));
        m_bytes.insert(m_bytes.end(), text.begin(), text.end());
    }
};

// Of a save, which may hold anything: past the end there is nothing, and that is told at last.
class KeptBytes
{
    std::span<const u8> m_rest;
    bool m_whole = true;

public:
    explicit KeptBytes(const std::span<const u8> bytes) : m_rest(bytes) {}
    bool is_whole() const { return m_whole; }
    std::span<const u8> take(const size_t count)
    {
        m_whole &= count <= m_rest.size();
        const auto taken = m_rest.first(m_whole ? count : 0);
        m_rest = m_rest.subspan(taken.size());
        return taken;
    }
    template <typename Value>
        requires std::is_trivially_copyable_v<Value>
    Value get()
    {
        Value value{};
        if (const auto bytes = take(sizeof(Value)); m_whole)
            std::memcpy(&value, bytes.data(), sizeof(Value));
        return value;
    }
    std::string_view text()
    {
        const u32 length = get<u32>();
        m_whole &= length <= longest_name;
        const auto bytes = take(m_whole ? length : 0);
        return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
    }
};

// What the engine tells before every tick is not kept.
// The particles on the video card are not known here: they are born anew. So are the cells of grids, which are many.
bool is_known(const Emitter& emitter) { return !emitter.card && !emitter.grid; }
bool is_kept(const Layout::Entry& entry) { return !std::string_view(entry.name).starts_with("engine."); }

void put_names(Writer& out, const Layout& layout)
{
    out.put(u32(std::ranges::count_if(layout.entries, is_kept)));
    for (const Layout::Entry& entry : layout.entries)
        if (is_kept(entry))
        {
            out.put(std::string_view(entry.name));
            out.put(u8(entry.type.kind));
            out.put(u8(entry.type.width));
        }
}

struct Column // of the numbers that were written
{
    const Layout::Entry* entry; // none when nobody knows it any more
    u32 width;
    bool may_be_ticket;
};

// The tickets of then and those of now.
using Tickets = std::unordered_map<u32, u32>;
float renewed(const Tickets& tickets, const Column& column, const float number)
{
    if (!column.may_be_ticket || tickets.empty())
        return number;
    const auto known = tickets.find(std::bit_cast<u32>(number));
    return known == tickets.end() ? number : std::bit_cast<float>(known->second);
}

std::vector<Column> read_names(KeptBytes& in, const Layout& layout)
{
    std::vector<Column> columns;
    const u32 count = in.get<u32>();
    for (u32 i = 0; i < count && in.is_whole(); ++i)
    {
        const std::string_view name = in.text();
        const Type type{Kind(in.get<u8>()), in.get<u8>()};
        const Layout::Entry* const entry = layout.find(name);
        columns.push_back({entry && entry->type == type ? entry : nullptr, type.width, type == types::whole});
    }
    return columns;
}

void put_placement(Writer& out, const Placement& place)
{
    out.put(place.position);
    out.put(place.rotation);
    out.put(place.scale);
}
} // namespace

std::vector<u8> Player::keep(const Handle handle, const u32 depth) const
{
    std::vector<u8> bytes;
    const Slot* const slot = find(handle);
    if (!slot)
        return bytes;
    Troupe& troupe = *slot->troupe;
    const Instance& it = troupe.instances[slot->instance];
    Writer out(bytes);
    out.put(mark);
    out.put(version);
    out.put(std::string_view(troupe.effect->name));
    put_placement(out, it.place);
    out.put(it.velocity);
    out.put(it.seed);
    out.put(it.ticks);
    out.put(it.speed);
    out.put(u8(u32(it.fresh) | u32(it.stopping) << 1 | u32(it.paused) << 2 | u32(it.hidden) << 3 | u32(it.in_hand) << 4 | u32(it.repeats) << 5 | u32(it.follows) << 6));

    std::vector<std::pair<u32, const Carried*>> all;
    if (it.carries && depth < deepest)
        for (const auto& [ticket, carried] : m_carried)
            if (carried.whose == handle && (!carried.child || find(carried.child)))
                all.emplace_back(ticket, &carried);
    out.put(u32(all.size()));
    for (const auto& [ticket, carried] : all)
    {
        out.put(ticket);
        out.put(u8(!carried->child));
        if (carried->child)
        {
            const std::vector<u8> child = keep(carried->child, depth + 1);
            out.put(std::string_view(reinterpret_cast<const char*>(child.data()), child.size()));
            continue;
        }
        out.put(carried->sound);
        out.put(carried->position);
        out.put(carried->volume);
        out.put(carried->pitch);
    }

    put_names(out, troupe.effect->instance);
    const float* const numbers = troupe.numbers(slot->instance);
    for (const Layout::Entry& entry : troupe.effect->instance.entries)
        for (u32 i = 0; is_kept(entry) && i < entry.type.width; ++i)
            out.put(numbers[(entry.slot + i) * instance_lanes]);

    out.put(u32(std::ranges::count_if(troupe.effect->emitters, is_known)));
    for (u32 part = 0; part < troupe.parts.size(); ++part)
    {
        const Emitter& emitter = *troupe.parts[part].emitter;
        if (!is_known(emitter))
            continue;
        const Crowd& crowd = troupe.crowd(slot->instance, part);
        out.put(std::string_view(emitter.name));
        out.put(crowd.next);
        out.put(crowd.living);
        put_names(out, emitter.particle);
        for (u32 i = 0; i < crowd.pages.size(); ++i)
            for (u32 lane = 0; lane < crowd.pages[i].lanes; ++lane)
                for (const Layout::Entry& entry : emitter.particle.entries)
                    for (u32 k = 0; is_kept(entry) && k < entry.type.width; ++k)
                        out.put(crowd.pages[i].numbers[(entry.slot + k) * troupe.parts[part].lanes + lane]);
    }
    return bytes;
}

Handle Player::restore(const std::span<const u8> bytes, const u32 depth)
{
    KeptBytes in(bytes);
    if (in.get<u32>() != mark || in.get<u32>() != version)
        return {};
    const std::string_view name = in.text();
    Start start;
    start.must_play = true;
    start.place.position = in.get<Fvector>();
    start.place.rotation = in.get<Fvector4>();
    start.place.scale = in.get<Fvector>();
    start.velocity = in.get<Fvector>();
    start.seed = in.get<u32>();
    const u32 ticks = in.get<u32>();
    const float speed = in.get<float>();
    const u8 flags = in.get<u8>();
    start.in_hand = flags & 16;
    start.repeats = flags & 32;
    if (!in.is_whole())
        return {};
    const Handle handle = play(name, start);
    if (!find(handle))
        return {};

    // What is carried comes first: its new tickets go into the numbers.
    Tickets tickets;
    std::vector<Handle> children;
    const u32 count = in.get<u32>();
    for (u32 i = 0; i < count && in.is_whole(); ++i)
    {
        const u32 was = in.get<u32>(), now = m_tickets.fetch_add(1, std::memory_order_relaxed);
        if (in.get<u8>())
        {
            const std::string_view sound = in.text();
            const Fvector position = in.get<Fvector>();
            const float volume = in.get<float>(), pitch = in.get<float>();
            if (!in.is_whole() || !std::isfinite(volume) || !std::isfinite(pitch))
                continue;
            const Carried carried{handle, {}, name_of_sound(sound), position, std::max(volume, 0.f), std::max(pitch, 0.01f)};
            m_carried.emplace(now, carried);
            m_waiting.push_back({Played::Deed::Begins, now, carried.sound, position, carried.volume, carried.pitch, true, handle});
        }
        else
        {
            const auto kept = in.take(in.get<u32>());
            const Handle child = depth < deepest ? restore(kept, depth + 1) : Handle{};
            Instance* const its = instance_of(child);
            if (!its)
                continue;
            its->ticket = now;
            its->carrier = handle.index;
            its->carrier_generation = handle.generation;
            m_carried.emplace(now, Carried{handle, child, {}});
            children.push_back(child);
        }
        tickets.emplace(was, now);
    }
    const Slot* const slot = find(handle);
    if (!slot)
        return {};
    Troupe& troupe = *slot->troupe;
    const u32 instance = slot->instance, fold = instance / instance_lanes, own = 1u << instance % instance_lanes;
    Instance& it = troupe.instances[instance];
    it.ticks = ticks;
    it.speed = std::isfinite(speed) ? std::max(speed, 0.f) : 1;
    it.stopping = flags & 2;
    it.paused = flags & 4;
    it.hidden = flags & 8;
    it.follows = flags & 64;
    it.carries = !tickets.empty();
    if (!(flags & 1))
    {
        // What the file did not have then begins as it does in a new one.
        if (troupe.start)
        {
            constexpr std::array<float, instance_lanes> no_time{};
            tell(troupe, fold, own, no_time);
            run_instances(troupe, troupe.start, fold, own);
        }
        it.fresh = false;
    }

    float* const numbers = troupe.numbers(instance);
    // An emitter whose particles were not kept begins anew as a whole.
    const auto begins_anew = [&](const std::string_view its_name) {
        return std::ranges::any_of(troupe.effect->emitters, [&](const Emitter& emitter) {
            return !is_known(emitter) && its_name.size() > emitter.name.size() && its_name.starts_with(emitter.name) && its_name[emitter.name.size()] == '.';
        });
    };
    for (const Column& column : read_names(in, troupe.effect->instance))
        for (u32 i = 0; i < column.width; ++i)
        {
            const float number = in.get<float>();
            if (column.entry && in.is_whole() && !begins_anew(column.entry->name))
                numbers[(column.entry->slot + i) * instance_lanes] = renewed(tickets, column, number);
        }

    const u32 emitters = in.get<u32>();
    for (u32 of = 0; of < emitters && in.is_whole(); ++of)
    {
        const std::string_view its_name = in.text();
        const auto part = std::ranges::find_if(troupe.parts, [&](const Troupe::Part& known) { return known.emitter->name == its_name; });
        const bool fits = part != troupe.parts.end() && is_known(*part->emitter);
        const u32 next = in.get<u32>(), living = in.get<u32>();
        // The columns point into the layout.
        static const Layout nothing;
        const std::vector<Column> columns = read_names(in, fits ? part->emitter->particle : nothing);
        u32 width = 0;
        for (const Column& column : columns)
            width += column.width;
        const auto rows = in.take(size_t(living) * width * sizeof(float));
        if (!fits || !in.is_whole() || !width)
            continue;
        Crowd& crowd = troupe.crowd(instance, u32(part - troupe.parts.begin()));
        crowd.next = next;
        crowd.living = std::min(living, part->emitter->most);
        it.living += crowd.living;
        for (u32 i = 0; i < crowd.living; ++i)
        {
            if (i % part->lanes == 0)
            {
                crowd.pages.add(part->numbers);
                Page& page = crowd.pages.last();
                page.lanes = 0;
                for (const Layout::Entry& entry : part->emitter->particle.entries)
                    for (u32 k = 0; k < entry.type.width; ++k)
                    {
                        const Standard* const standard = find_standard(entry.name);
                        const float value = standard ? standard->value[k] : 0.f;
                        std::fill_n(page.numbers.get() + (entry.slot + k) * part->lanes, part->lanes,
                            entry.type.kind == Kind::Float ? value : entry.type.kind == Kind::Int ? std::bit_cast<float>(s32(value))
                                                                                                  : std::bit_cast<float>(value != 0 ? ~0u : 0u));
                    }
            }
            Page& page = crowd.pages.last();
            const float* row = reinterpret_cast<const float*>(rows.data()) + size_t(i) * width;
            for (const Column& column : columns)
            {
                for (u32 k = 0; column.entry && k < column.width; ++k)
                {
                    float number;
                    std::memcpy(&number, row + k, sizeof(float));
                    page.numbers[(column.entry->slot + k) * part->lanes + page.lanes] = renewed(tickets, column, number);
                }
                row += column.width;
            }
            ++page.lanes;
        }
        if (part->is_herd && crowd.living)
        {
            crowd.herd = std::make_unique<Herd>();
            crowd.herd->fresh = crowd.living;
        }
    }
    if (in.is_whole())
        return handle;
    for (const Handle child : children)
        remove(child);
    remove(handle);
    return {};
}
} // namespace effects
