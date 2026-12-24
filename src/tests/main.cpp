// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// GrizzlyTests: the engine's own objects under test, without a window, a renderer or a game.
//
//     GrizzlyTests [--list] [--game <folder>] [--path-log <file>] [--record] [--log] [suite | suite.test | suite*] ...
//
// --log prints the engine's log as it is written; without it, only the end of it when the engine stops on an error.
// Ends with 0, with 1 when a test failed, 2 when none was found and 77 when every one of them was skipped.
#include "xrEngine/stdafx.h"

#include "check.h"

#include <chrono>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <map>
#include <semaphore>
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
bool g_record, g_print_log;
bool g_file_system;
std::deque<std::string> g_log;
std::vector<void (*)()> g_at_end;

constexpr int no_tests = 2, broken = 3, all_skipped = 77;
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
        const auto path = std::filesystem::temp_directory_path() / std::format("grizzly_tests_{}", GetCurrentProcessId());
        std::filesystem::create_directories(path);
        return path.string();
    }();
    return folder;
}

void start_file_system()
{
    if (g_file_system)
        return;
    g_file_system = true;
    const std::string config = scratch_folder() + "\\fsgame.ltx";
    std::ofstream(config, std::ios::binary) << "$app_data_root$ = false|false|$fs_root$|appdata\\\n"
                                               "$logs$ = false|false|$app_data_root$|logs\\\n"
                                               "$game_saves$ = false|false|$app_data_root$|savedgames\\\n"
                                               "$game_data$ = true|false|$fs_root$|gamedata\\\n"
                                               "$game_ai$ = true|false|$game_data$|ai\\\n"
                                               "$game_spawn$ = true|false|$game_data$|spawns\\\n"
                                               "$game_levels$ = true|false|$game_data$|levels\\\n"
                                               "$game_meshes$ = true|false|$game_data$|meshes\\\n"
                                               "$game_anims$ = true|false|$game_data$|anims\\\n"
                                               "$game_dm$ = true|false|$game_data$|meshes\\\n"
                                               "$game_shaders$ = true|false|$game_data$|shaders\\\n"
                                               "$game_sounds$ = true|false|$game_data$|sounds\\\n"
                                               "$game_textures$ = true|false|$game_data$|textures\\\n"
                                               "$game_config$ = true|false|$game_data$|configs\\\n"
                                               "$game_scripts$ = true|false|$game_data$|scripts\\\n"
                                               "$level$ = false|false|$game_levels$\n";
    FS._initialize(config.c_str());
}

void make_evaluation_functions()
{
    for (const char* name : {"common/WeaponEffectiveness", "common/CreatureEffectiveness", "common/IntCreatureEffectiveness",
             "common/AccWeaponEffectiveness", "common/FinCreatureEffectiveness", "common/VictoryProbability", "common/EntityCost",
             "common/Expediency", "common/SurgeDeathProbability", "common/EquipmentValue", "common/MainWeaponValue",
             "common/SmallWeaponValue", "alife/TerrainType", "alife/WeaponAttackTimes", "alife/WeaponSuccessProbability",
             "alife/EnemyDetectability", "alife/EnemyDetectProbability", "alife/EnemyRetreatProbability",
             "alife/AnomalyDetectProbability", "alife/AnomalyInteractProbability", "alife/AnomalyRetreatProbability",
             "alife/BirthPercentage", "alife/BirthProbability", "alife/BirthSpeed"})
    {
        const std::filesystem::path path = std::filesystem::path(scratch_folder()) / "gamedata/ai" / (std::string(name) + ".efd");
        std::filesystem::create_directories(path.parent_path());
        const struct
        {
            u32 version{1}, format{0};
            u32 variables{0}, function{0};
            float min{0.f}, max{1.f};
            u32 patterns{0};
        } empty;
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(&empty), sizeof(empty));
    }
}

void set_settings(const std::string& text)
{
    static std::string kept;
    static std::unique_ptr<IReader> reader;
    static std::unique_ptr<CInifile> ini;
    kept = text;
    reader = std::make_unique<IReader>(kept.data(), kept.size());
    ini = std::make_unique<CInifile>(reader.get());
    pSettings = pSettingsGrizzly = pGameIni = ini.get();
}

bool mount_game(bool original)
{
    if (!game_folder())
        return skip("needs --game"), false;
    static const bool mounted = [original] {
        start_file_system();
        std::filesystem::path archives = std::filesystem::path(g_game) / "database";
        if (original)
        {
            const std::filesystem::path own = std::filesystem::path(scratch_folder()) / "database";
            std::filesystem::create_directories(own);
            for (const char* name : {"configs.xdb0", "xtra.xdb0"})
            {
                if (std::filesystem::exists(archives / name))
                    std::filesystem::copy_file(archives / name, own / name);
            }
            archives = own;
        }
        if (!std::filesystem::is_directory(archives) || std::filesystem::is_empty(archives))
            return false;
        FS.append_path("$game_database$", (archives.string() + "\\").c_str(), nullptr, true);
        return true;
    }();
    if (!mounted)
        skip("no archives in the database folder of --game");
    return mounted;
}

void at_end(void (*run)()) { g_at_end.push_back(run); }

static void leave_nothing_behind()
{
    for (const auto run : g_at_end)
        run();
    if (g_file_system)
        FS._destroy();
    std::error_code error;
    std::filesystem::current_path(std::filesystem::temp_directory_path(), error);
    std::filesystem::remove_all(scratch_folder(), error);
}

// The engine stopped on a fatal error: what it said last is the answer, with no report and no dialog.
static LONG WINAPI stopped(EXCEPTION_POINTERS* exception)
{
    if (exception && exception->ExceptionRecord->ExceptionCode != EXCEPTION_BREAKPOINT)
        xrDebug::LogStackTrace("the stack:", exception->ContextRecord);
    for (const std::string& line : g_log)
        printf("    %s\n", line.c_str());
    if (exception)
        printf("    the engine stopped with the exception %#lx\n", exception->ExceptionRecord->ExceptionCode);
    else
        printf("    terminated: an exception nobody caught\n");
    fflush(stdout);
    std::error_code error;
    std::filesystem::current_path(std::filesystem::temp_directory_path(), error);
    std::filesystem::remove_all(scratch_folder(), error);
    TerminateProcess(GetCurrentProcess(), broken);
    return EXCEPTION_EXECUTE_HANDLER;
}

static bool read_golden(const char* name, std::string& text)
{
    std::ifstream file(golden_folder() + "/" + name, std::ios::binary);
    if (!file)
        return fail(name, 0, "the golden is recorded", "run with --record"), false;
    text.assign(std::istreambuf_iterator<char>(file), {});
    std::erase(text, '\r');
    return true;
}

// The two lines from shortly before the place where they part, short enough to be read.
static std::string difference(const std::string& recorded, const std::string& now)
{
    const size_t part = std::ranges::mismatch(recorded, now).in1 - recorded.begin();
    const size_t from = part > 60 ? part - 60 : 0;
    const auto shown = [from](const std::string& line) {
        return (from ? "..." : "") + line.substr(from, 160) + (line.size() > from + 160 ? "..." : "");
    };
    return std::format("recorded '{}', now '{}'", shown(recorded), shown(now));
}

void golden_list(const char* name, const std::string& text)
{
    if (g_record)
        return golden(name, text);
    std::string recorded;
    if (!read_golden(name, recorded))
        return;
    const auto key = [](const std::string& line) { return line.substr(0, line.find('\t')); };
    std::map<std::string, std::string> now;
    std::string line;
    for (std::istringstream lines(text); std::getline(lines, line);)
        CHECK(now.emplace(key(line), line).second, "%s: '%s' is there twice", name, key(line).c_str());
    size_t kept = 0;
    std::istringstream lines(recorded);
    for (int number = 1; std::getline(lines, line); ++number)
    {
        const auto found = now.find(key(line));
        kept += found != now.end();
        if (found == now.end() || found->second != line)
            fail(name, number, "the golden holds", "%s", difference(line, found == now.end() ? "<gone>" : found->second).c_str());
    }
    if (now.size() > kept)
        printf("    %s: %zu more than recorded, hold them with --record\n", name, now.size() - kept);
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
    std::string recorded;
    if (!read_golden(name, recorded))
        return;
    std::istringstream expected(recorded), actual(text);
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

struct Totals
{
    size_t run{};
    int failed{}, skipped{};

    void print() const { printf("%zu tests, %d failed, %d skipped\n", run, failed, skipped); }
    int code() const { return failed ? 1 : !run ? no_tests : size_t(skipped) == run ? all_skipped : 0; }
};

static int run_here(const std::vector<const Test*>& chosen)
{
    Totals totals;
    for (const Test* t : chosen)
    {
        const int before = g_failures;
        g_skipped = nullptr;
        const Stopwatch watch;
        t->run();
        const bool bad = g_failures != before;
        ++totals.run;
        totals.failed += bad;
        totals.skipped += g_skipped && !bad;
        printf("%-7s %s.%s  %.1f ms%s%s\n", bad ? "FAILED" : g_skipped ? "skipped" : "ok", t->suite, t->name, watch.ms(),
            g_skipped ? "  " : "", g_skipped ? g_skipped : "");
        fflush(stdout);
    }
    totals.print();
    return totals.code();
}

// Runs one suite in a process of its own and returns what it printed; `ended` is false when it did not come to its end.
static std::string run_apart(const std::string& command, bool& ended)
{
    std::string text;
    // (The command interpreter takes the outer quotes away.)
    if (FILE* pipe = _popen(("\"" + command + " 2>&1\"").c_str(), "rt"))
    {
        char block[4096];
        while (const size_t size = fread(block, 1, sizeof(block), pipe))
            text.append(block, size);
        const int code = _pclose(pipe);
        ended = code == 0 || code == 1 || code == all_skipped;
        if (!ended)
            text += std::format("    the suite ended with the code {:#x}\n", unsigned(code));
    }
    return text;
}

static int run_suites(const std::vector<const Test*>& chosen, const std::string& program)
{
    // (The engine's own pool takes every core in each of them: a few at a time are enough. A measurement runs alone.)
    std::map<std::string, std::string> suites;
    bool alone = false;
    for (const Test* t : chosen)
    {
        suites[t->suite] += std::format(" {}.{}", t->suite, t->name);
        alone |= std::string_view(t->suite).ends_with("_bench");
    }
    std::counting_semaphore<> turn(alone ? 1 : 4);
    struct Result
    {
        std::string text;
        bool ended;
    };
    std::vector<std::pair<std::string, std::future<Result>>> results;
    for (const auto& [suite, tests] : suites)
    {
        std::string command = std::format("\"{}\"{}{}{}{}{}", program, g_record ? " --record" : "", g_print_log ? " --log" : "",
            g_game.empty() ? "" : std::format(" --game \"{}\"", g_game),
            g_path_log.empty() ? "" : std::format(" --path-log \"{}\"", g_path_log), tests);
        results.emplace_back(suite, std::async(std::launch::async, [&turn, command = std::move(command)] {
            turn.acquire();
            Result result{{}, false};
            result.text = run_apart(command, result.ended);
            turn.release();
            return result;
        }));
    }

    Totals totals;
    for (auto& [suite, result] : results)
    {
        const Result r = result.get();
        Totals of;
        const size_t last = r.ended ? r.text.rfind('\n', r.text.size() - 2) + 1 : r.text.size();
        const bool counted = r.ended && sscanf_s(r.text.c_str() + last, "%zu tests, %d failed, %d skipped", &of.run, &of.failed, &of.skipped) == 3;
        fwrite(r.text.data(), 1, counted ? last : r.text.size(), stdout);
        if (!counted)
        {
            printf("FAILED  %s\n", suite.c_str());
            of = {1, 1, 0};
        }
        fflush(stdout);
        totals = {totals.run + of.run, totals.failed + of.failed, totals.skipped + of.skipped};
    }
    totals.print();
    return totals.code();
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
        else if (a == "--log")
            g_print_log = true;
        else if (a == "--game" && i + 1 < argc)
            g_game = std::filesystem::absolute(argv[++i]).string();
        else if (a == "--path-log" && i + 1 < argc)
            g_path_log = std::filesystem::absolute(argv[++i]).string();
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
    if (list)
    {
        for (const Test* t : chosen)
            printf("%s.%s\n", t->suite, t->name);
        return chosen.empty() ? no_tests : 0;
    }
    if (std::ranges::any_of(chosen, [&](const Test* t) { return strcmp(t->suite, chosen.front()->suite); }))
        return run_suites(chosen, argv[0]);

    // A test must not wait for anybody: a fatal error prints and ends the program, and so does a run that hangs. What the
    // engine writes beside itself goes with the scratch folder.
    _putenv_s("GRIZZLY_UNATTENDED", "1");
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::minutes(5));
        printf("    a suite ends within five minutes: this one hangs\n");
        fflush(stdout);
        TerminateProcess(GetCurrentProcess(), broken);
    }).detach();
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    std::filesystem::current_path(scratch_folder());
    SetLogCB(LogCallback([](void*, const char* line) {
        if (g_print_log)
            printf("    %s\n", line), fflush(stdout);
        g_log.emplace_back(line);
        if (g_log.size() > 40)
            g_log.pop_front();
    }, nullptr));
    xrDebug::Initialize("");
    Core.Initialize("GrizzlyTests", "-no_xms", false);
    SetUnhandledExceptionFilter(&stopped);
    std::set_terminate([] { stopped(nullptr); });
    const int code = run_here(chosen);
    fflush(stdout);
    leave_nothing_behind();
    // (The modules' statics were never started as a game: their destructors are not run.)
    TerminateProcess(GetCurrentProcess(), UINT(code));
    return code;
}
} // namespace tests

int main(int argc, char** argv) { return tests::run(argc, argv); }
