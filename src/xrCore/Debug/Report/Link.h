// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Block.h"

#include <memory>
#include <optional>

// The way between the game and its reporter: the memory both see, a sign that a question stands and a sign that it is
// answered (Platform/<system>/Report/Link.cpp).
namespace Report
{
struct Game;

enum class Sign
{
    given,
    ended, // the other process has
    late,
};

// ---- of the game. A thread that has failed comes by here: nothing is allocated, no lock is taken.

// The memory; null when the system gives none.
Block* share_block();
// Starts one beside the game. The one before has ended.
bool start_reporter();
bool reporter_runs();
void sign_to_reporter();
Sign wait_for_reporter(u32 milliseconds);
// Until it has ended by itself, and forgets it.
void part_with_reporter(u32 milliseconds);

// The failure in the system's form, or what the asking thread has to tell of the others, where only the game itself can.
void put_failure(Question& question, Platform::Fault& fault);
void put_threads(Question& question);

// How much the system and the game have worked since they started, in one unit.
struct Work
{
    u64 system{};
    u64 idle{}; // of it
    u64 game{};
    u64 read_bytes{}, written_bytes{};
};
bool count_work(Work& work);

// ---- of the reporter.

struct Post
{
    Block* block;
    std::shared_ptr<const Game> game;
};
// What a reporter inherits; nothing in a program that was not started as one. Whatever becomes of it, it shows no window.
std::optional<Post> take_post();
Sign wait_for_game();
void sign_to_game();
// A game that runs has the processor before its reporter; one that stands waits for it.
void give_way(bool give);
// The code of a failure that ended the game past every handler in it. The end by a player, a console or the system is none.
std::optional<u32> fatal_end_of(const Game& game);

// The program as a reporter. Returns when the game has ended or let it go.
int serve(const Post& post);
} // namespace Report
