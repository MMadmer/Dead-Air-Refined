// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the processor and the video card tell each other about the particles that live on the card. Everything is words
// of 32 bits. The particles lie in pages of `page_lanes` in one buffer, the ground: a page is a head, whose first word
// is how many live in it, then a column for each number of a particle. The living are the first of their page. A group
// of a dispatch works on one page: it goes over the living, closes their ranks and puts the newborn behind them, in
// place. So the crowds of all instances of an emitter are one dispatch over a list of pages. A crowd that grows gets more
// ground elsewhere: each piece of it has an order of its own.
#pragma once

#include "xrEffects/Program/Program.h"

namespace effects::card
{
constexpr u32 page_head = 16; // words
constexpr u32 page_words(const u32 slots) { return page_head + slots * page_lanes; }

// Of an entry of the list of pages: the order it is of and the number of the page in its piece.
constexpr u32 entry_page_bits = 18;
constexpr u32 entry_of(const u32 order, const u32 page) { return order << entry_page_bits | page; }
constexpr u32 most_orders = 1u << (32 - entry_page_bits), most_pages = 1u << entry_page_bits;

// The buffers every kernel knows, by their registers.
enum Read : u32
{
    Entries, // of the list of pages
    Orders,  // Order or Look
    Words,   // the numbers of the instances, spawners, views
    Tables,  // the curves and the constants of the programs
    reads,
};
// Pictures of the world for those who ask about it, their registers behind those.
enum Picture : u32
{
    Scene = reads, // the last frame's geometry: the packed normal and the depth in the camera's space, 0 for the sky
    Air,           // what moves the air besides the weather, metres a second; it repeats every 128, 64 and 128 metres
    pictures_end,
};
enum Write : u32
{
    Ground,
    States, // of the crowds
    Counts, // of what is told, born of it and shown; zero when a round begins
    Told,   // what particles have told and who is born of it; of a look its records
    Keys,   // of a look what its records are sorted by
    writes,
};

// What stands in the constants of a dispatch.
struct Pass
{
    u32 first; // of the entries, or of the orders
    u32 count;
    u32 pad[2];
    // The camera the scene was drawn with: what gives a point's three coordinates in its space, then the way from there to the
    // picture (what is multiplied, then what is added) and the picture's size, 0 without a scene.
    float view[3][4];
    float project[4];
    float size[2];
    u32 unused[2];
    float air[4]; // the middle of the volume, and more than 0 while anything of it moves
};
static_assert(sizeof(Pass) == 112);

// What a crowd does in a round.
struct Order
{
    u32 ground;          // the first word of the piece
    u32 page;            // the number of its first page in the crowd
    u32 ready;           // pages of the crowd that have been written before; the others hold nothing yet
    u32 state;           // the first word of its state
    u32 numbers;         // of the instance, in the words
    u32 constants;       // of the program of the living, among the tables
    u32 birth_constants; // and of the newborn
    u32 births;          // asked for by the spawners, all together
    u32 fill;            // births go to the pages before this one; of a stage: how many times it has run in this tick
    u32 next;            // the number of the first newborn
    u32 spawners;        // in the words, a Spawned for each spawner of the emitter
    float dt;
    u32 telling;         // in the words: a Telling for each of its events, then one for each of their listeners
    u32 hearing;         // of the newborn of an event: their Telling, in the words; of a stage: its Meeting
    u32 most;            // living at once
    u32 seed;            // of the chances of this round
};
static_assert(sizeof(Order) == 64);

// Of a grid of an instance: a row for each emitter of its effect, behind the instance's numbers and the points of its body.
struct GridRow
{
    u32 ground; // the first word of its cells, no_slot when there are none
    u32 turned; // of each doubled number (Grid::doubled): whether it is read in its second column as the round begins
};

// Births of a spawner.
struct Spawned
{
    u32 end;            // the births of this and the spawners before it
    float first, every; // seconds
    u32 group;
};

// Where rows of an event go, or who is born of them: a row's number and which of its births it is.
struct Telling
{
    u32 counter; // among the counts
    u32 first;   // among the told
    u32 most;    // rows or births
    u32 of;      // of births: the counter of those already given out
};

// Where those lie that a stage meets, in the words. They are sorted by cells: by where they are or by their numbers. The
// table holds for each cell the place behind the last of its rows, those of a cell lie behind those of the one before it.
struct Meeting
{
    u32 table; // its first cell among the told; there are whole blocks of them
    u32 mask;  // of a cell's number
    u32 sums;  // how many are in each block of cells, among the told
    u32 rows;  // the first of them, among the told
};
constexpr u32 block_cells = 1024;

// The state of a crowd, which only the card writes.
struct State
{
    u32 living;
    u32 taken;    // births given out in this round
    u32 room;     // births there may be
    u32 pages;    // the last page anyone lives in, + 1
    u32 least[3]; // floats, their bits changed so that whole numbers compare as they do
    u32 greatest[3];
    u32 pad[6];
};
static_assert(sizeof(State) == 64);

// How a renderer of a crowd is made ready to be drawn.
struct Look
{
    u32 ground;
    u32 page;
    u32 ready;
    u32 numbers;
    u32 constants;
    u32 records; // the first of its own, a record is sixteen words
    u32 room;    // of them
    u32 counter; // of those that are seen
    u32 given;   // the number of the draw, a cell of each record
    u32 view;    // in the words: a View
    u32 keys;    // the first of its keys, when they are sorted
    u32 order;   // its place among the sorted ones, the upper bits of their keys
    u32 pad[4];
};
static_assert(sizeof(Look) == 64);

struct View
{
    float sides[6][4]; // what lies before all of them is seen
    float way[4];      // the camera's forward; with it a point's depth
};

// Of a key: the upper bits are the look's `order`, the others the depth, the farthest first. All of them: nothing is there.
constexpr u32 depth_bits = 20;

u32 constexpr sortable(const u32 bits) { return bits & 0x80000000u ? ~bits : bits | 0x80000000u; }
u32 constexpr unsorted(const u32 bits) { return bits & 0x80000000u ? bits & 0x7fffffffu : ~bits; }
} // namespace effects::card
