// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Keeps the books of the particles that live on the video card: where each crowd lies, how many of it there may be, and
// what the card has to do in a frame. The card tells how many there are a few frames later; until then the books hold what
// there can be at most.
#pragma once

#include "Kernels.h"

#include "xrCore/_vector3d.h"

#include "Common/Noncopyable.hpp"

#include <array>
#include <map>

namespace effects
{
struct Holder;
}

namespace effects::card
{
// The particles of one emitter of one instance.
struct Crowd
{
    struct Piece
    {
        u32 ground; // its first word
        u32 page;   // the number of its first page
        u32 pages;
    };
    struct Round // the card has not told of yet
    {
        u32 number, births, fill;
    };

    std::vector<Piece> pieces;
    std::vector<Round> rounds;
    u32 state = no_slot;
    u32 since = 0;   // the first round of it
    u32 answered = 0;
    u32 ready = 0;   // pages that have been written
    u32 high = 0;    // pages somebody may live in
    u32 living = 0;  // at most
    u32 page_words = 0;
    u32 idle = 0;    // rounds in which the last piece was not needed
    u32 turned = 0;  // of the cells of a grid: GridRow::turned
    bool has_ticked = false; // the cells of a grid
    bool is_measured = false;
    Fvector least{}, greatest{}; // its box, as the card told it

    u32 pages() const { return pieces.empty() ? 0 : pieces.back().page + pieces.back().pages; }
};

// What a crowd has to do in a tick.
struct Want
{
    Crowd* crowd;
    const Emitter* emitter;
    u32 number;   // of the emitter in its effect
    u32 births;   // of all spawners
    u32 next;     // the number of the first of them
    u32 spawners; // where their `Spawned` are among the words; of a grid that is not born yet: the bits of cell.in_level
};

// The tick of an instance: its wants lie side by side.
struct Ask
{
    float dt;
    u32 numbers; // of the instance, among the words
    u32 seed;
    u32 first, count;
    bool hears; // what is told in it is answered
    u32 grids = no_slot; // the rows of its grids, among the words
};

// Who is born of what the world has told: their number in the order of the births and the row each of them is told of.
struct Hearing
{
    u32 want, handler;
    u32 births, count; // two words each: the row, then the number of the birth among those of the row and how many there are
    u32 rows;          // the first number of the first row
};

// So many points of what an instance is on, behind its numbers: each number of on_body's answer for all of them, then the next.
void put_surface(std::vector<u32>& words, const Holder& holder, u32 points);

// What some instances have to do in a tick.
struct Work
{
    std::vector<Ask> asks;
    std::vector<Want> wants;
    std::vector<Hearing> heard;
    std::vector<u32> words;

    void clear();
    void add(const Work& other);
};

struct Dispatch
{
    u32 kernel;
    u32 first, count; // of the entries, or of the orders
    bool waits;       // for all before it
};

// What the card has to do before it shows anything. Its rounds follow each other.
struct Book
{
    std::vector<u32> entries;
    std::vector<Order> orders;
    std::vector<u32> words;
    std::vector<u32> counts; // as they are at the beginning
    std::vector<Dispatch> dispatches;
    u32 told = 0;            // words that are needed
    u32 round = 0;           // the last one
};

// Particles of one renderer of one instance, or of several that are drawn together.
struct Drawing
{
    u32 records, room; // of its own
    u32 counter;
    bool sorted;       // its keys begin at `keys`
    u32 keys;
};

// What of it is seen.
struct Sight
{
    std::vector<u32> entries;
    std::vector<Look> looks;
    std::vector<u32> words;
    std::vector<Dispatch> dispatches;
    std::vector<Drawing> drawings;
    u32 records = 0, keys = 0;

    void clear();
};

class Keeper : private Noncopyable
{
    struct Task
    {
        u32 phase, kernel, order, pages;
        bool is_whole = false; // goes over the pages of its order and needs no list of them
        std::pair<u32, u32> rank() const { return {phase, kernel}; }
    };

    Book m_book;
    bool m_is_taken = true;
    u32 m_round = 0;
    u32 m_ground = 0, m_states = 0;       // words and states that have ever been given out
    std::map<u32, u32> m_free_ground;     // the first word of what is free and how many
    std::vector<u32> m_free_states;
    std::vector<State> m_answers;
    u32 m_answers_round = 0;
    std::vector<Task> m_tasks;

    static constexpr u32 most_ground = 128u << 20; // words

    bool take_ground(u32 words, u32& at);
    void free_ground(u32 at, u32 words);
    u32 make_room(Crowd& crowd, u32 pages, u32 most);
    void order(const Want& want, const Order& like, u32 phase, const Kernels::One& kernel, u32 pages);
    static void write_dispatches(std::vector<Task>& tasks, std::vector<u32>& entries, std::vector<Dispatch>& dispatches);

public:
    // Before the ticks of a frame. False when nobody has done what is in the book for long: time stands still for the card.
    bool begin();
    // A round: each instance is in it once.
    void add_round(const Work& work);
    // What the card has told of the crowd since it was last looked at. Different crowds on any threads.
    void hear(Crowd& crowd) const;
    // The crowd is no more.
    void release(Crowd& crowd);
    // The records of a crowd of a renderer; a drawing it is put into, or none for one of its own.
    void look(Sight& sight, const Crowd& crowd, const Kernels& kernels, u32 renderer, bool sorted, u32 numbers, u32 given, u32 view, u32 drawing = no_slot) const;
    static void finish(Sight& sight);

    const Book& book() const { return m_book; }
    // The card does what is in the book.
    void take() { m_is_taken = true; }
    u32 ground_words() const { return m_ground; }
    u32 states() const { return m_states; }
    // How things stood after a round.
    void answer(u32 round, std::span<const State> states);
};
} // namespace effects::card
