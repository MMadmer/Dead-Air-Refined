// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What is drawn of the effects in a frame: records for the video card, and which of them belong together.
#pragma once

#include "Columns.h"
#include "Player.h"

#include <bit>
#include <span>

namespace effects
{
// 64 bytes of any kind of renderer. What stands in them say the cells of the kind (Show.cpp) and the shaders that read
// them.
struct Record
{
    std::array<u32, cells_in_record> cells;

    float number(const u32 cell) const { return std::bit_cast<float>(cells[cell]); }
    Fvector place() const { return {number(0), number(1), number(2)}; }
    // The first number of half precision in a cell, or the second.
    float half(const u32 cell, const u32 which) const
    {
        const u32 bits = cells[cell] >> which * 16;
        return std::bit_cast<float>((bits & 0x8000) << 16 | std::bit_cast<u32>(std::bit_cast<float>((bits & 0x7fff) << 13) * 0x1p112f));
    }
};
static_assert(sizeof(Record) == 64);

std::span<const Cell> cells_of(Shown shown);

// Where the cells of a grid lie in the world.
struct GridBox
{
    Fvector corner, x, y, z; // the edges go from the corner
};

// Particles of one renderer of one instance.
struct Drawn
{
    const Effect* effect;
    const Emitter* emitter;
    const Renderer* renderer;
    Handle handle;
    u32 first; // of the records, or of the quads of the ribbons
    u32 count;
    Box bounds;
    float distance; // of their middle
    float fade;     // 1 is whole; what is far fades away
    bool in_hand;
    u32 drawing = no_slot; // of the sight, when the video card makes its records
    GridBox box{};         // for what shows the cells of a grid
};

// How a renderer lays its ribbons.
struct RibbonShape
{
    static constexpr u32 most_steps = 16;

    u32 steps;  // between two points; 0: as many as the bend asks for
    u32 turns;  // strips round the middle
    bool tube;  // they lie on a circle, else all go through the middle
    enum class Mapped : u8 { Whole, Metre, Given } mapped; // what the texture goes over
    float tiles; // how often

    explicit RibbonShape(const Settings& settings);
};

// A piece of a ribbon between two points, or a part of it when it bends.
struct RibbonQuad
{
    u32 point; // the record it begins with, the next one follows it
    u32 step : 8;
    u32 steps : 8;
    u32 begins : 1; // there is no point before
    u32 ends : 1;   // and none after the next
    u32 turn : 5; // which of the strips round the middle
    u32 turns : 5;
    u32 tube : 1; // they lie on a circle, else all go through the middle
    u32 : 3;
};
static_assert(sizeof(RibbonQuad) == 8);

class Show
{
public:
    static constexpr u32 kinds = 8; // of renderers: Shown

private:
    struct Item
    {
        Troupe* troupe;
        u32 instance, part, show;
        u32 room; // records that are its own, from `first`
    };

    struct CardItem
    {
        Item of;
        Shown shown;
        u32 drawn;
    };

    std::array<std::vector<Item>, kinds> m_items;
    std::vector<CardItem> m_card_items;
    card::Sight m_sight;
    std::array<std::vector<Drawn>, kinds> m_drawn;
    std::array<std::vector<Record>, kinds> m_records;
    std::vector<RibbonQuad> m_quads;
    std::vector<std::vector<RibbonQuad>> m_quads_of; // of each ribbon renderer, before they are put together
    float m_milliseconds = 0;
    Fvector m_eye{}, m_forward{};
    float m_size_at_one = 0;

    void list(Player& player, const Viewer& viewer);
    void look(const Player& player, const Viewer& viewer);
    void fill(const Player& player, const Viewer& viewer, Shown shown, u32 number);

public:
    // Of all effects that are in sight, after their tick.
    void make(Player& player, const Viewer& viewer);

    std::span<const Drawn> drawn(const Shown shown) const { return m_drawn[u32(shown)]; }
    std::span<const Record> records(const Shown shown) const { return m_records[u32(shown)]; }
    std::span<const RibbonQuad> quads() const { return m_quads; }
    // What the video card has to do for its own particles.
    const card::Sight& sight() const { return m_sight; }
    float milliseconds() const { return m_milliseconds; }
    // Who has looked at it, and how large a metre is a metre away, a part of the picture.
    const Fvector& eye() const { return m_eye; }
    const Fvector& forward() const { return m_forward; }
    float size_at_one() const { return m_size_at_one; }
};
} // namespace effects
