// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Keeper.h"
#include "xrEffects/Play/Show.h"

#include "xrEffects/Program/Functions.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <bit>

namespace effects::card
{
namespace
{
// configs\engine\effects.ltx
struct CardPace
{
    u32 most_waiting; // rounds nobody has done
    u32 idle_rounds;  // after which ground that is not needed is given back
    u32 most_told;    // of an event in a round

    void Read(const Tuning::Section& in)
    {
        in(most_waiting, "most_waiting", 1);
        in(idle_rounds, "idle_rounds");
        in(most_told, "most_told", page_lanes);
        most_told = most_told / page_lanes * page_lanes;
    }
};
const Tuning::Table<CardPace> g_card_pace{"engine_effects_card"};

u32 pages_of(const u32 particles) { return (particles + page_lanes - 1) / page_lanes; }

template <typename T>
u32 append(std::vector<u32>& words, const T& record)
{
    const u32 at = u32(words.size());
    words.resize(at + sizeof(T) / sizeof(u32));
    std::memcpy(words.data() + at, &record, sizeof(T));
    return at;
}
} // namespace

void put_surface(std::vector<u32>& words, const Holder& holder, const u32 points)
{
    constexpr u32 columns = 9;
    const size_t first = words.size();
    words.resize(first + size_t(points) * columns);
    float* const to = reinterpret_cast<float*>(words.data() + first);
    std::array<float, page_lanes> picks;
    std::array<u32, page_lanes> asked;
    asked.fill(~0u);
    const float* const arguments[]{picks.data()};
    for (u32 done = 0; done < points; done += page_lanes)
    {
        for (u32 lane = 0; lane < page_lanes; ++lane)
            picks[lane] = (float(done + lane) + 0.5f) / float(points);
        std::array<float*, columns> answers;
        for (u32 column = 0; column < columns; ++column)
            answers[column] = to + size_t(column) * points + done;
        world_function(world_body).processor({.holder = &holder, .lanes = page_lanes, .asked = asked.data(), .arguments = arguments, .argument_count = 1,
            .answers = answers.data(), .answer_count = columns});
    }
}

void Work::clear()
{
    asks.clear();
    wants.clear();
    heard.clear();
    words.clear();
}

void Work::add(const Work& other)
{
    const u32 word = u32(words.size()), want = u32(wants.size());
    words.insert(words.end(), other.words.begin(), other.words.end());
    for (Ask ask : other.asks)
    {
        ask.numbers += word;
        ask.first += want;
        if (ask.grids != no_slot)
            ask.grids += word;
        asks.push_back(ask);
    }
    for (Want one : other.wants)
    {
        one.spawners += word;
        wants.push_back(one);
    }
    for (Hearing one : other.heard)
    {
        one.want += want;
        one.births += word;
        one.rows += word;
        heard.push_back(one);
    }
}

void Sight::clear()
{
    entries.clear();
    looks.clear();
    words.clear();
    dispatches.clear();
    drawings.clear();
    records = keys = 0;
}

bool Keeper::take_ground(const u32 words, u32& at)
{
    for (auto it = m_free_ground.begin(); it != m_free_ground.end(); ++it)
    {
        const auto [first, size] = *it;
        if (size < words)
            continue;
        at = first;
        m_free_ground.erase(it);
        if (size > words)
            m_free_ground.emplace(first + words, size - words);
        return true;
    }
    // What is free at the end grows.
    if (!m_free_ground.empty())
        if (const auto last = std::prev(m_free_ground.end()); last->first + last->second == m_ground)
        {
            if (last->first + words > most_ground)
                return false;
            at = last->first;
            m_free_ground.erase(last);
            m_ground = at + words;
            return true;
        }
    if (m_ground + words > most_ground)
        return false;
    at = m_ground;
    m_ground += words;
    return true;
}

void Keeper::free_ground(u32 at, u32 words)
{
    auto next = m_free_ground.lower_bound(at);
    if (next != m_free_ground.end() && at + words == next->first)
    {
        words += next->second;
        next = m_free_ground.erase(next);
    }
    if (next != m_free_ground.begin())
        if (const auto before = std::prev(next); before->first + before->second == at)
        {
            before->second += words;
            return;
        }
    m_free_ground.emplace(at, words);
}

// Answers how many pages there are, which may be fewer than asked for.
u32 Keeper::make_room(Crowd& crowd, const u32 pages, const u32 most)
{
    const u32 there = crowd.pages();
    if (pages <= there)
    {
        // The last piece goes when it has not been needed for a while.
        crowd.idle = !crowd.pieces.empty() && std::max(pages, crowd.high) <= crowd.pieces.back().page ? crowd.idle + 1 : 0;
        if (crowd.idle > g_card_pace->idle_rounds)
        {
            const Crowd::Piece last = crowd.pieces.back();
            free_ground(last.ground, last.pages * crowd.page_words);
            crowd.pieces.pop_back();
            crowd.ready = std::min(crowd.ready, last.page);
            crowd.idle = 0;
        }
        return pages;
    }
    crowd.idle = 0;
    const u32 more = std::min(std::max(pages - there, there), most - there);
    u32 ground;
    if (!take_ground(more * crowd.page_words, ground))
        return there;
    if (!crowd.pieces.empty() && crowd.pieces.back().ground + crowd.pieces.back().pages * crowd.page_words == ground)
        crowd.pieces.back().pages += more;
    else
        crowd.pieces.push_back({ground, there, more});
    return pages;
}

void Keeper::hear(Crowd& crowd) const
{
    if (crowd.state == no_slot || m_answers_round < crowd.since || m_answers_round <= crowd.answered || crowd.state >= m_answers.size())
        return;
    const State& state = m_answers[crowd.state];
    crowd.answered = m_answers_round;
    std::erase_if(crowd.rounds, [&](const Crowd::Round& round) { return s32(round.number - m_answers_round) <= 0; });
    crowd.living = state.living;
    crowd.high = state.pages;
    for (const Crowd::Round& round : crowd.rounds)
    {
        crowd.living += round.births;
        crowd.high = std::max(crowd.high, round.fill);
    }
    if (!state.living)
        return;
    crowd.is_measured = true;
    const auto point = [](const u32 (&ends)[3]) {
        return Fvector{std::bit_cast<float>(unsorted(ends[0])), std::bit_cast<float>(unsorted(ends[1])), std::bit_cast<float>(unsorted(ends[2]))};
    };
    crowd.least = point(state.least);
    crowd.greatest = point(state.greatest);
}

bool Keeper::begin()
{
    if (m_is_taken)
    {
        m_book.entries.clear();
        m_book.orders.clear();
        m_book.words.clear();
        m_book.counts.clear();
        m_book.dispatches.clear();
        m_book.told = 0;
        m_is_taken = false;
    }
    return std::ranges::count(m_book.dispatches, beginning(), &Dispatch::kernel) < g_card_pace->most_waiting;
}

// An order for each piece of the first pages of a crowd.
void Keeper::order(const Want& want, const Order& like, const u32 phase, const Kernels::One& kernel, const u32 pages)
{
    for (const Crowd::Piece& piece : want.crowd->pieces)
    {
        if (piece.page >= pages)
            break;
        Order& made = m_book.orders.emplace_back(like);
        made.ground = piece.ground;
        made.page = piece.page;
        m_tasks.push_back({phase, kernel.kernel, u32(m_book.orders.size()) - 1, std::min(pages - piece.page, piece.pages)});
    }
}

void Keeper::write_dispatches(std::vector<Task>& tasks, std::vector<u32>& entries, std::vector<Dispatch>& dispatches)
{
    std::ranges::stable_sort(tasks, {}, &Task::rank);
    for (size_t begin = 0, end; begin < tasks.size(); begin = end)
    {
        const u32 first = u32(entries.size());
        for (end = begin; end < tasks.size() && tasks[begin].rank() == tasks[end].rank(); ++end)
        {
            if (tasks[end].is_whole)
                dispatches.push_back({tasks[end].kernel, tasks[end].order, tasks[end].pages, !end || tasks[end].phase != tasks[end - 1].phase});
            for (u32 page = 0; page < tasks[end].pages && !tasks[end].is_whole; ++page)
                entries.push_back(entry_of(tasks[end].order, page));
        }
        if (!tasks[begin].is_whole)
            dispatches.push_back({tasks[begin].kernel, first, u32(entries.size()) - first, !begin || tasks[begin].phase != tasks[begin - 1].phase});
    }
    tasks.clear();
}

void Keeper::add_round(const Work& work)
{
    const auto& [asks, wants, heard, words] = work;
    const u32 round = ++m_round, base = u32(m_book.words.size()), first_order = u32(m_book.orders.size());
    m_book.words.insert(m_book.words.end(), words.begin(), words.end());
    m_book.round = round;

    struct Now // of a want
    {
        u32 births, fill;
        u32 begins, orders; // of the tick itself
    };
    std::vector<Now> now(wants.size());
    for (const Ask& ask : asks)
        for (u32 i = ask.first; i < ask.first + ask.count; ++i)
        {
            const Want& want = wants[i];
            Crowd& crowd = *want.crowd;
            if (want.emitter->grid)
                continue;
            if (crowd.state == no_slot)
            {
                if (m_free_states.empty())
                    m_free_states.push_back(m_states++);
                crowd.state = m_free_states.back();
                m_free_states.pop_back();
                crowd.since = round;
                crowd.answered = 0;
                crowd.page_words = page_words(want.emitter->particle.slots);
            }
            hear(crowd);
        }

    // The living go on and the spawners' newborn come. One crowd's orders lie side by side, as those of the beginning.
    for (const Ask& ask : asks)
        for (u32 i = ask.first; i < ask.first + ask.count; ++i)
        {
            const Want& want = wants[i];
            Crowd& crowd = *want.crowd;
            const Emitter& emitter = *want.emitter;
            if (emitter.grid)
                continue;
            const u32 most_pages_of = std::min(pages_of(emitter.most), most_pages);
            const u32 births = std::min(want.births, emitter.most);
            Now& it = now[i];
            it.fill = births ? std::min(pages_of(crowd.living + births), most_pages_of) : 0;
            it.fill = std::min(it.fill, make_room(crowd, it.fill, most_pages_of));
            it.births = it.fill ? births : 0;
            const u32 pages = std::max(crowd.high, it.fill);
            it.begins = u32(m_book.orders.size());
            const Order like{.ready = crowd.ready, .state = u32(crowd.state * (sizeof(State) / sizeof(u32))), .numbers = base + ask.numbers,
                .constants = emitter.card->life.constants, .birth_constants = emitter.card->birth_constants, .births = it.births, .fill = it.fill,
                .next = want.next, .spawners = base + want.spawners, .dt = ask.dt, .most = emitter.most, .seed = ask.seed};
            if (pages)
                order(want, like, ask.grids != no_slot, emitter.card->life, pages);
            else if (!emitter.handlers.empty())
                m_book.orders.push_back(like); // for its state alone
            it.orders = u32(m_book.orders.size()) - it.begins;
            crowd.ready = std::max(crowd.ready, pages);
            crowd.high = pages;
        }
    const u32 crowds = u32(m_book.orders.size()) - first_order;

    // The cells of a grid are born before anybody asks for them.
    for (const Ask& ask : asks)
        for (u32 i = ask.first; i < ask.first + ask.count; ++i)
        {
            const Want& want = wants[i];
            if (!want.emitter->grid)
                continue;
            Crowd& crowd = *want.crowd;
            const u32 pages = want.emitter->grid->pages();
            crowd.page_words = page_words(columns_of(*want.emitter));
            if (crowd.pieces.empty() && make_room(crowd, pages, pages) == pages)
            {
                const Order like{.ground = crowd.pieces[0].ground, .numbers = base + ask.numbers, .birth_constants = want.emitter->card->cells.constants,
                    .spawners = base + want.spawners, .dt = ask.dt};
                m_tasks.push_back({0, want.emitter->card->cells.kernel, u32(m_book.orders.size()), pages, true});
                m_book.orders.push_back(like);
                crowd.ready = crowd.high = pages;
                crowd.living = want.emitter->most;
            }
            if (crowd.high)
                std::memcpy(&m_book.words[base + ask.grids + want.number * (sizeof(GridRow) / 4)], std::array{crowd.pieces[0].ground, crowd.turned}.data(), sizeof(GridRow));
        }

    // Who is born of what is told.
    const auto counter = [&] {
        m_book.counts.push_back(0);
        return u32(m_book.counts.size()) - 1;
    };
    const auto bear = [&](const Ask& ask, const u32 which, const u32 handler, const u32 births, const Telling& mine, const Telling& rows) {
        const Want& want = wants[which];
        Crowd& crowd = *want.crowd;
        const Emitter& emitter = *want.emitter;
        const u32 most_pages_of = std::min(pages_of(emitter.most), most_pages);
        u32 fill = std::min(pages_of(crowd.living + now[which].births + births), most_pages_of);
        fill = std::min(fill, make_room(crowd, fill, most_pages_of));
        if (!fill)
            return;
        const u32 hearing = append(m_book.words, mine);
        append(m_book.words, rows);
        const Kernels::One& kernel = emitter.card->births[handler];
        const Order like{.ready = crowd.ready, .state = u32(crowd.state * (sizeof(State) / sizeof(u32))), .numbers = base + ask.numbers,
            .birth_constants = kernel.constants, .next = want.next, .dt = ask.dt, .hearing = hearing, .most = emitter.most, .seed = ask.seed};
        order(want, like, 1 + (ask.grids != no_slot) + handler, kernel, fill);
        crowd.ready = std::max(crowd.ready, fill);
        crowd.high = std::max(crowd.high, fill);
        now[which].births += births;
        now[which].fill = std::max(now[which].fill, fill);
    };
    for (const Ask& ask : asks)
        for (const Hearing& one : heard)
            if (one.want >= ask.first && one.want < ask.first + ask.count)
                bear(ask, one.want, one.handler, one.count, {0, base + one.births, one.count, counter()}, {0, base + one.rows, 0, 0});
    for (const Ask& ask : asks)
        for (u32 i = ask.first; i < ask.first + ask.count; ++i)
        {
            const Want& want = wants[i];
            const Emitter& emitter = *want.emitter;
            const Kernels& kernels = *emitter.card;
            if (emitter.events.empty() || !want.crowd->high || !now[i].orders)
                continue;
            const u32 rows = std::min({(want.crowd->living + now[i].births + page_lanes - 1) / page_lanes * page_lanes, pages_of(emitter.most) * page_lanes, g_card_pace->most_told});
            const u32 telling = u32(m_book.words.size());
            const auto room = [&](const u32 needed) { return std::exchange(m_book.told, m_book.told + needed); };
            std::vector<Telling> tellings;
            for (const Event& event : emitter.events)
                tellings.push_back({counter(), room(rows * std::max(event.record.slots, 1u)), rows, 0});
            struct Birth
            {
                u32 want, handler, event, births;
            };
            std::vector<Birth> born;
            for (const Listener& listener : kernels.listeners)
            {
                Birth birth{no_slot, listener.handler, listener.event, 0};
                for (u32 k = ask.first; k < ask.first + ask.count; ++k)
                    if (wants[k].number == listener.emitter)
                        birth.want = k;
                if (birth.want != no_slot && ask.hears)
                {
                    const Emitter& of = *wants[birth.want].emitter;
                    birth.births = std::min(rows * of.handlers[listener.handler].most, pages_of(of.most) * page_lanes);
                }
                tellings.push_back({counter(), room(birth.births * 2), birth.births, counter()});
                born.push_back(birth);
            }
            for (const Telling& one : tellings)
                append(m_book.words, one);
            for (u32 k = 0; k < now[i].orders; ++k)
                m_book.orders[now[i].begins + k].telling = telling;
            for (u32 k = 0; k < born.size(); ++k)
                if (born[k].births)
                    bear(ask, born[k].want, born[k].handler, born[k].births, tellings[emitter.events.size() + k], tellings[born[k].event]);
        }

    // Then the stages, and what is remembered until the card answers.
    constexpr u32 stages_from = 1000, repeats_most = 64, steps = 5; // of a stage that meets others
    const auto meet = [&](const Ask& ask, const Stage& stage, const Kernels::Sorting& sorting, Order& like, const u32 phase) {
        const Want* others = nullptr;
        for (u32 k = ask.first; k < ask.first + ask.count; ++k)
            if (wants[k].number == stage.of)
                others = &wants[k];
        if (!others || !others->crowd->high)
            return false;
        const u32 room = others->crowd->high * page_lanes, cells = std::max(std::bit_ceil(room * 2), block_cells), blocks = cells / block_cells;
        const bool in_cells = stage.within > 0 || stage.meets == Stage::Meets::Linked;
        const u32 table = m_book.told, sums = table + cells, rows = sums + blocks;
        m_book.told = rows + room * sorting.row;
        like.hearing = append(m_book.words, Meeting{table, in_cells ? cells - 1 : 0, sums, rows});
        const Order theirs{.ready = others->crowd->ready, .state = like.state, .numbers = like.numbers, .dt = ask.dt, .hearing = like.hearing,
            .most = others->emitter->most, .seed = ask.seed};
        m_book.orders.push_back(theirs);
        const u32 of_table = u32(m_book.orders.size()) - 1;
        for (u32 time = 0; time < std::min(stage.repeats, repeats_most); ++time)
        {
            const u32 first = phase + time * steps;
            m_tasks.push_back({first, emptying(), of_table, blocks});
            order(*others, theirs, first + 1, {sorting.count, 0}, others->crowd->high);
            m_tasks.push_back({first + 2, summing(), of_table, blocks});
            order(*others, theirs, first + 3, {sorting.place, 0}, others->crowd->high);
        }
        return true;
    };
    for (const Ask& ask : asks)
    {
        // Where there are grids each pass sees what those of the emitters before it have done.
        u32 passes = 0;
        for (u32 i = ask.first; i < ask.first + ask.count; ++i)
        {
            const Want& want = wants[i];
            Crowd& crowd = *want.crowd;
            const Emitter& emitter = *want.emitter;
            if (!crowd.high)
                continue;
            const u32 before = ask.grids != no_slot ? std::exchange(passes, passes + u32(emitter.stages.size())) : 0;
            for (u32 stage = 0; stage < emitter.stages.size(); ++stage)
            {
                const Kernels::One& kernel = emitter.card->stages[stage];
                Order like{.ready = crowd.ready, .state = u32(crowd.state * (sizeof(State) / sizeof(u32))), .numbers = base + ask.numbers,
                    .constants = kernel.constants, .dt = ask.dt, .most = emitter.most, .seed = ask.seed};
                const Stage& its = emitter.stages[stage];
                if (its.once && crowd.has_ticked)
                    continue;
                const u32 phase = stages_from + (before + stage) * repeats_most * steps;
                if (its.meets != Stage::Meets::Nobody && !meet(ask, its, emitter.card->sortings[stage], like, phase))
                    continue;
                for (u32 time = 0; time < std::min(its.repeats, repeats_most); ++time)
                {
                    like.fill = time;
                    if (!emitter.grid)
                    {
                        order(want, like, phase + time * steps + steps - 1, kernel, crowd.high);
                        continue;
                    }
                    like.ground = crowd.pieces[0].ground;
                    m_tasks.push_back({phase + time * steps, kernel.kernel, u32(m_book.orders.size()), crowd.high, true});
                    m_book.orders.push_back(like);
                }
            }
            if (emitter.grid)
            {
                crowd.has_ticked = true;
                for (u32 place = 0; place < emitter.grid->doubled.size(); ++place)
                    crowd.turned ^= u32(is_turned(emitter, place, u32(emitter.stages.size()))) << place;
                continue;
            }
            crowd.living = std::min(crowd.living + now[i].births, pages_of(emitter.most) * page_lanes);
            crowd.rounds.push_back({round, now[i].births, now[i].fill});
        }
    }

    if (m_tasks.empty())
        return;
    m_book.dispatches.push_back({beginning(), first_order, crowds, true});
    write_dispatches(m_tasks, m_book.entries, m_book.dispatches);
}

void Keeper::release(Crowd& crowd)
{
    for (const Crowd::Piece& piece : crowd.pieces)
        free_ground(piece.ground, piece.pages * crowd.page_words);
    if (crowd.state != no_slot)
        m_free_states.push_back(crowd.state);
    crowd = {};
}

void Keeper::answer(const u32 round, const std::span<const State> states)
{
    m_answers.assign(states.begin(), states.end());
    m_answers_round = round;
}

void Keeper::look(Sight& sight, const Crowd& crowd, const Kernels& kernels, const u32 renderer, const bool sorted, const u32 numbers, const u32 given,
    const u32 view, u32 drawing) const
{
    const u32 room = crowd.high * page_lanes;
    if (!room)
        return;
    if (drawing == no_slot)
    {
        drawing = u32(sight.drawings.size());
        sight.drawings.push_back({sight.records, 0, drawing, sorted, sight.keys});
    }
    Drawing& into = sight.drawings[drawing];
    const Kernels::One& kernel = kernels.looks[renderer];
    for (const Crowd::Piece& piece : crowd.pieces)
    {
        if (piece.page >= crowd.high)
            break;
        sight.looks.push_back({.ground = piece.ground, .page = piece.page, .ready = crowd.ready, .numbers = numbers, .constants = kernel.constants,
            .records = into.records, .room = 0, .counter = into.counter, .given = given, .view = view, .keys = into.keys, .order = drawing});
        const u32 look = u32(sight.looks.size()) - 1, first = u32(sight.entries.size());
        for (u32 page = 0; page < std::min(crowd.high - piece.page, piece.pages); ++page)
            sight.entries.push_back(entry_of(look, page));
        sight.dispatches.push_back({kernel.kernel, first, u32(sight.entries.size()) - first, false});
    }
    into.room += room;
    // Those of cells are smaller.
    sight.records += room * kernel.words / u32(cells_in_record);
    if (sorted)
        sight.keys += room;
}

// The dispatches of one kernel become one.
void Keeper::finish(Sight& sight)
{
    std::ranges::stable_sort(sight.dispatches, {}, &Dispatch::kernel);
    std::vector<u32> entries;
    entries.reserve(sight.entries.size());
    std::vector<Dispatch> together;
    for (const Dispatch& one : sight.dispatches)
    {
        if (together.empty() || together.back().kernel != one.kernel)
            together.push_back({one.kernel, u32(entries.size()), 0, together.empty()});
        together.back().count += one.count;
        entries.insert(entries.end(), sight.entries.begin() + one.first, sight.entries.begin() + one.first + one.count);
    }
    sight.entries = std::move(entries);
    sight.dispatches = std::move(together);
}
} // namespace effects::card
