// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Registration and checks of the engine's native tests. A suite is one file src/tests/<area>_tests.cpp:
//
//     TEST(core, shared_str_move_releases)
//     {
//         CHECK(a == b);
//         CHECK_NEAR(speed, 5.f, 0.1f, "slope %d", degrees);
//     }
//
// Labels: a suite named "<area>_bench" runs only when it is asked for by name.
#pragma once

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

namespace tests
{
struct Test
{
    const char* suite;
    const char* name;
    void (*run)();
    Test* next;

    Test(const char* suite, const char* name, void (*run)());
};

// Counts a failure and prints it (the first 40 of a run).
void fail(const char* file, int line, const char* expression, const char* format = "", ...);
// The test cannot run here: a folder of the game or a level it needs is not given.
void skip(const char* reason);

// The folder given by --game, or null; the folder src/tests/golden; whether --record was given.
const char* game_folder();
// The file given by --path-log: the paths a game asked for (path_query_log.h).
const char* path_log();
std::string golden_folder();
bool recording();
// A folder of this run alone, removed when the run ends.
const std::string& scratch_folder();
// Starts the engine's file system over the scratch folder: $fs_root$ is it, $app_data_root$ and $logs$ lie in it.
void start_file_system();
// Called when the run ends, before the scratch folder goes: a file of it that is still open would stay.
void at_end(void (*run)());
// Compares a text with the golden of that name, or writes it when recording.
void golden(const char* name, const std::string& text);
// Mounts the archives of --game over the scratch folder, read only: its levels are $game_data$\levels. False without a game.
bool mount_game();

// A repeatable random sequence.
struct Random
{
    unsigned seed{1};
    unsigned next() { return seed = seed * 1664525u + 1013904223u; }
    float operator()(float lo, float hi) { return lo + (hi - lo) * float(next() >> 8) / float(1 << 24); }
    unsigned below(unsigned n) { return n ? unsigned((unsigned long long)(next()) * n >> 32) : 0; }
};

struct Stopwatch
{
    std::chrono::steady_clock::time_point start{std::chrono::steady_clock::now()};
    double ms() const { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); }
};
} // namespace tests

#define TEST(suite_, name_) \
    static void test_##suite_##_##name_(); \
    static tests::Test registered_##suite_##_##name_{#suite_, #name_, &test_##suite_##_##name_}; \
    static void test_##suite_##_##name_()

#define CHECK(x, ...) \
    do \
    { \
        if (!(x)) \
            tests::fail(__FILE__, __LINE__, #x, ##__VA_ARGS__); \
    } while (false)

#define CHECK_NEAR(a, b, tolerance, ...) CHECK(std::fabs(double(a) - double(b)) <= double(tolerance), ##__VA_ARGS__)
