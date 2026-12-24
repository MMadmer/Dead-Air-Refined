// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// GrizzlyTests: the engine's own objects under test, without a window, a renderer or a game.
//
//     GrizzlyTests [--list] [--game <folder>] [--path-log <file>] [--record] [suite | suite.test | suite*] ...
#include "xrCore/xrCore.h"

#include "xrCore/Platform/File.h"
#include "xrCore/Platform/System.h"

#include "check.h"

#include <chrono>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <thread>
#include <vector>

namespace tests
{
namespace
{
Test* g_first;
std::atomic<int> g_failures{0};
const char* g_skipped;
std::string g_game, g_path_log;
bool g_record;
bool g_scratch, g_file_system;
std::vector<void (*)()> g_at_end;
} // namespace

Test::Test(const char* suite_, const char* name_, void (*run_)()) : suite(suite_), name(name_), run(run_), next(g_first)
{
    g_first = this;
}

void fail(const char* file, int line, const char* expression, const char* format, ...)
{
    if (++g_failures > 40)
        return;
    char text[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    const char* name = strrchr(file, '\\');
    if (const char* slash = strrchr(file, '/'); slash > name)
        name = slash;
    printf("    FAILED %s:%d: %s %s\n", name ? name + 1 : file, line, expression, text);
}

void skip(const char* reason) { g_skipped = reason; }
const char* game_folder() { return g_game.empty() ? nullptr : g_game.c_str(); }
const char* path_log() { return g_path_log.empty() ? nullptr : g_path_log.c_str(); }
std::string golden_folder() { return GRIZZLY_TESTS_FOLDER "/golden"; }
bool recording() { return g_record; }

const std::string& scratch_folder()
{
    static const std::string folder = [] {
        const std::string path = Platform::full_path((std::filesystem::temp_directory_path() / "").string().c_str()) + std::format("grizzly_tests_{}", Platform::process_id());
        std::filesystem::create_directories(Platform::native_path(path.c_str()));
        return path;
    }();
    g_scratch = true;
    return folder;
}

void start_file_system()
{
    if (g_file_system)
        return;
    g_file_system = true;
    const std::string config = scratch_folder() + "\\fsgame.ltx";
    std::ofstream(Platform::native_path(config.c_str()), std::ios::binary) << "$app_data_root$ = false| false| $fs_root$| appdata\\\r\n"
                                               "$logs$ = false| false| $app_data_root$| logs\\\r\n"
                                               "$game_data$ = true| false| $fs_root$| gamedata\\\r\n";
    FS._initialize(config.c_str());
}

void at_end(void (*run)()) { g_at_end.push_back(run); }

static void leave_nothing_behind()
{
    for (const auto run : g_at_end)
        run();
    if (g_file_system)
        FS._destroy();
    std::error_code error;
    if (g_scratch)
        std::filesystem::remove_all(Platform::native_path(scratch_folder().c_str()), error);
}

void golden(const char* name, const std::string& text)
{
    const std::string path = golden_folder() + "/" + name;
    if (g_record)
    {
        std::filesystem::create_directories(std::filesystem::path(path).parent_path());
        std::ofstream(path, std::ios::binary) << text;
        return;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return fail(name, 0, "the golden is recorded", "run with --record");
    std::istringstream expected(std::string(std::istreambuf_iterator<char>(file), {})), actual(text);
    std::string a, b;
    for (int line = 1;; ++line)
    {
        const bool has_a = bool(std::getline(expected, a)), has_b = bool(std::getline(actual, b));
        if (!has_a && !has_b)
            return;
        if (has_a != has_b || a != b)
            return fail(name, line, "the golden holds", "recorded '%s', now '%s'", has_a ? a.c_str() : "<end>", has_b ? b.c_str() : "<end>");
    }
}

bool mount_game()
{
    if (!game_folder())
        return skip("needs --game"), false;
    static const bool mounted = [] {
        start_file_system();
        FS.append_path("$game_database$", (g_game + "\\database\\").c_str(), nullptr, true);
        return true;
    }();
    return mounted;
}

static bool matches(const Test& test, const std::vector<std::string>& asked)
{
    const std::string suite = test.suite, full = suite + "." + test.name;
    if (asked.empty())
        return !suite.ends_with("_bench");
    for (const std::string& a : asked)
    {
        if (a == suite || a == full || (a.ends_with('*') && full.starts_with(a.substr(0, a.size() - 1))))
            return true;
    }
    return false;
}

static int run(int argc, char** argv)
{
    std::vector<std::string> asked;
    bool list = false;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--list")
            list = true;
        else if (a == "--record")
            g_record = true;
        else if (a == "--game" && i + 1 < argc)
            g_game = argv[++i];
        else if (a == "--path-log" && i + 1 < argc)
            g_path_log = argv[++i];
        else
            asked.push_back(a);
    }

    std::vector<const Test*> chosen;
    for (const Test* t = g_first; t; t = t->next)
    {
        if (matches(*t, asked))
            chosen.push_back(t);
    }
    std::ranges::sort(chosen, [](const Test* a, const Test* b) {
        const int order = strcmp(a->suite, b->suite);
        return order ? order < 0 : strcmp(a->name, b->name) < 0;
    });

    int failed = 0, skipped = 0;
    for (const Test* t : chosen)
    {
        if (list)
        {
            printf("%s.%s\n", t->suite, t->name);
            continue;
        }
        const int before = g_failures;
        g_skipped = nullptr;
        const Stopwatch watch;
        t->run();
        const bool bad = g_failures != before;
        failed += bad;
        skipped += g_skipped && !bad;
        printf("%-7s %s.%s  %.1f ms%s%s\n", bad ? "FAILED" : g_skipped ? "skipped" : "ok", t->suite, t->name, watch.ms(),
            g_skipped ? "  " : "", g_skipped ? g_skipped : "");
        fflush(stdout);
    }
    if (!list)
        printf("%zu tests, %d failed, %d skipped\n", chosen.size(), failed, skipped);
    return failed ? 1 : chosen.empty() ? 2 : 0;
}
} // namespace tests

int main(int argc, char** argv)
{
    // A test must not wait for anybody: a fatal error prints and ends the program, and so does a run that hangs.
    Platform::set_variable("GRIZZLY_UNATTENDED", "1");
    std::set_terminate([] {
        fprintf(stderr, "terminated: an exception nobody caught\n");
        fflush(nullptr);
        Platform::end_process(3);
    });
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::minutes(5));
        fprintf(stderr, "a run of tests ends within five minutes: this one hangs\n");
        fflush(nullptr);
        Platform::end_process(4);
    }).detach();

    xrDebug::Initialize("");
    Core.Initialize("GrizzlyTests", "-no_xms", false);
    const int code = tests::run(argc, argv);
    fflush(stdout);
    tests::leave_nothing_behind();
    // (The modules' statics were never started as a game: their destructors are not run.)
    Platform::end_process(code);
}
