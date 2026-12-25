// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Debug/Report/Report.h"

#include <signal.h>
#include <ucontext.h>
#include <unistd.h>

#include <string>

namespace Report
{
struct Game
{
    int process; // a descriptor of it, which stays its own after its end
    pid_t id;
    const Threads& threads; // what it tells of them

    Game(const int descriptor, const pid_t number, const Threads& told) : process(descriptor), id(number), threads(told) {}
    ~Game() { close(process); }
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    std::string file(const pcstr name) const { return "/proc/" + std::to_string(id) + '/' + name; }
};

// What stands in Question::failure.
struct Failure
{
    siginfo_t info;
    gregset_t registers;
    int count;
    void* frames[128]; // the first ones are the handler's
};
static_assert(sizeof(Failure) <= sizeof(Question::failure));

inline Failure& failure_of(Question& question) { return reinterpret_cast<Failure&>(question.failure); }
inline const Failure& failure_of(const Question& question) { return reinterpret_cast<const Failure&>(question.failure); }

// What stands in Threads::told: the threads of a question that is of no failure, the one it is about first.
struct ToldThread
{
    static constexpr int RUNS = -1, UNKNOWN = -2;

    u32 id;
    u32 lock_owner;
    int call; // of the system, that it is in
    int count;
    char name[32];
    gregset_t registers;
    void* frames[48];
};
struct ToldThreads
{
    u32 count;
    ToldThread thread[400];
};
static_assert(sizeof(ToldThreads) <= sizeof(Threads::told));

inline ToldThreads& told_threads(Threads& threads) { return reinterpret_cast<ToldThreads&>(threads.told); }
inline const ToldThreads& told_threads(const Threads& threads) { return reinterpret_cast<const ToldThreads&>(threads.told); }
inline u64 instruction_of(const gregset_t& registers) { return static_cast<u64>(registers[REG_RIP]); }
} // namespace Report
