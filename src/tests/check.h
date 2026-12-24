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
// Several suites run each in a process of its own: a suite may start the file system, the settings, the console or Lua and
// leave them as they are. A suite named "<area>_bench" runs only when it is asked for by name.
#pragma once

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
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

// A part this program plays for a test that starts it a second time: GrizzlyTests --as <name> [arguments]. Nothing of the
// tests is set up in it.
struct Role
{
    const char* name;
    int (*run)(int argc, char** argv); // the arguments after the name
    Role* next;

    Role(const char* name, int (*run)(int argc, char** argv));
};
// The program that runs, for a command line.
const std::string& this_program();

// Counts a failure and prints it (the first 40 of a run).
void fail(const char* file, int line, const char* expression, const char* format = "", ...);
void fail_near(
    const char* file, int line, const char* a, const char* b, double is, double wanted, const char* format = "", ...);
// The test cannot run here: a folder of the game or a level it needs is not given.
void skip(const char* reason);

// The folder given by --game, or null; the folder src/tests/golden; whether --record was given.
const char* game_folder();
// The file given by --path-log: the paths a game asked for (path_query_log.h).
const char* path_log();
std::string golden_folder();
bool recording();
// Compares a text with the golden of that name, or writes it when recording.
void golden(const char* name, const std::string& text);
// The same for a list that may grow, of lines "<name>\t<what holds of it>": every recorded line must still be there.
void golden_list(const char* name, const std::string& text);

// Whether a sine is here the very number it was where the goldens were recorded: every system rounds the last bit its own way.
#ifdef _MSC_VER
constexpr bool same_maths = true;
#else
constexpr bool same_maths = false;
#endif

// A name of the engine for the standard library.
std::filesystem::path on_disk(const std::string& path);
// A folder of this run alone, removed when the run ends: as the engine names it, and for the standard library's functions.
const std::string& scratch_folder();
std::filesystem::path scratch_path();
// Called when the run ends, before the scratch folder goes: a file of it that is still open would stay.
void at_end(void (*run)());
// Starts the engine's file system over the scratch folder: $fs_root$ is it, and everything else lies in it. Files a suite
// needs there are written before.
void start_file_system();
// The evaluation functions ai() and a person's server object ask for, each without a variable and a pattern. They are files of
// the scratch folder: made before the file system starts.
void make_evaluation_functions();
// The game's settings (pSettings, pSettingsGrizzly, pGameIni) made of this text.
void set_settings(const std::string& text);
// Mounts the archives of --game over the scratch folder, read only and without the game's loose files, modules and user
// data. False, with the reason said, without a game. `original` mounts the configs, scripts and spawns Dead Air itself
// shipped and nothing of ours: data that never changes, for goldens.
bool mount_game(bool original = false);
// The game's settings made of the mounted game's system.ltx.
void read_settings();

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

// Prints what the two are as well.
#define CHECK_NEAR(a, b, tolerance, ...) \
    do \
    { \
        if (const double near_a = double(a), near_b = double(b); !(std::fabs(near_a - near_b) <= double(tolerance))) \
            tests::fail_near(__FILE__, __LINE__, #a, #b, near_a, near_b, ##__VA_ARGS__); \
    } while (false)
