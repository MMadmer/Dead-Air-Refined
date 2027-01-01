// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// GrizzlyTests: the engine's own objects under test, without a window, a renderer or a game.
//
//     GrizzlyTests [--list] [--game <folder>] [--path-log <file>] [--record] [--log] [suite | suite.test | suite*] ...
//
// --log prints the engine's log as it is written; without it, only the end of it when the engine stops on an error.
// Ends with 0, with 1 when a test failed, 2 when none was found and 77 when every one of them was skipped.
#include "xrCore/xrCore.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Debug/StackTrace.h"
#include "xrCore/Platform/Fault.h"
#include "xrCore/Platform/File.h"
#include "xrCore/Platform/System.h"

#include "check.h"
#include "engine_data.h"
#include "xrXms/Layers.h"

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
#include <regex>
#include <semaphore>
#include <sstream>
#include <thread>
#include <vector>

extern CInifile* pGameIni;

namespace tests
{
namespace
{
namespace fs = std::filesystem;

Test* g_first;
Role* g_first_role;
std::string g_program;
std::atomic<int> g_failures{0};
const char* g_skipped;
std::string g_game, g_path_log;
bool g_record, g_print_log;
bool g_file_system;
std::deque<std::string> g_log;
std::vector<void (*)()> g_at_end;

constexpr int no_tests = 2, broken = 3, all_skipped = 77;

// (A build that watches every access of the memory takes many times as long.)
#ifdef __SANITIZE_ADDRESS__
constexpr std::chrono::minutes LONGEST_SUITE{20};
#else
constexpr std::chrono::minutes LONGEST_SUITE{5};
#endif
} // namespace

Test::Test(const char* suite_, const char* name_, void (*run_)()) : suite(suite_), name(name_), run(run_), next(g_first)
{
    g_first = this;
}

Role::Role(const char* name_, int (*run_)(int argc, char** argv)) : name(name_), run(run_), next(g_first_role)
{
    g_first_role = this;
}

const std::string& this_program() { return g_program; }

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

void fail_near(
    const char* file, const int line, const char* a, const char* b, const double is, const double wanted, const char* format, ...)
{
    char text[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    fail(file, line, std::format("{} is {:.6g}, not {} = {:.6g}:", a, is, b, wanted).c_str(), "%s", text);
}

void skip(const char* reason) { g_skipped = reason; }
const char* game_folder() { return g_game.empty() ? nullptr : g_game.c_str(); }
const char* path_log() { return g_path_log.empty() ? nullptr : g_path_log.c_str(); }
std::string golden_folder() { return GRIZZLY_TESTS_FOLDER "/golden"; }
bool recording() { return g_record; }

const std::string& scratch_folder()
{
    static const std::string folder = [] {
        const std::string path = Platform::full_path((fs::temp_directory_path() / "").string().c_str()) +
            std::format("grizzly_tests_{}", Platform::process_id());
        fs::create_directories(Platform::native_path(path.c_str()));
        return path;
    }();
    return folder;
}

fs::path on_disk(const std::string& path) { return Platform::native_path(path.c_str()); }
fs::path scratch_path() { return Platform::native_path(scratch_folder().c_str()); }

void start_file_system()
{
    if (g_file_system)
        return;
    g_file_system = true;
    const std::string config = scratch_folder() + "\\fsgame.ltx";
    std::ofstream(scratch_path() / "fsgame.ltx", std::ios::binary) << "$app_data_root$ = false|false|$fs_root$|appdata\\\n"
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
        const fs::path path = scratch_path() / "gamedata/ai" / (std::string(name) + ".efd");
        fs::create_directories(path.parent_path());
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

static void use_settings(std::unique_ptr<CInifile> settings)
{
    static std::unique_ptr<CInifile> used;
    used = std::move(settings);
    pSettings = pSettingsGrizzly = pGameIni = used.get();
}

void set_settings(const std::string& text)
{
    static std::string kept;
    static std::unique_ptr<IReader> reader;
    kept = text;
    reader = std::make_unique<IReader>(kept.data(), kept.size());
    use_settings(std::make_unique<CInifile>(reader.get()));
}

void read_settings()
{
    string_path file;
    use_settings(std::make_unique<CInifile>(FS.update_path(file, "$game_config$", "system.ltx")));
    static std::unique_ptr<CInifile> game;
    game = std::make_unique<CInifile>(FS.update_path(file, "$game_config$", "game.ltx"));
    pGameIni = game.get();
}

bool mount_game(bool original)
{
    if (!game_folder())
        return skip("needs --game"), false;
    static const bool mounted = [original] {
        start_file_system();
        fs::path archives = fs::path(g_game) / "database";
        if (original)
        {
            const fs::path own = scratch_path() / "database";
            fs::create_directories(own);
            for (const char* name : {"configs.xdb0", "xtra.xdb0"})
            {
                if (fs::exists(archives / name))
                    fs::copy_file(archives / name, own / name);
            }
            archives = own;
        }
        if (!fs::is_directory(archives) || fs::is_empty(archives))
            return false;
        FS.append_path("$game_database$", Platform::full_path((archives / "").string().c_str()).c_str(), nullptr, true);
        return true;
    }();
    if (!mounted)
        skip("no archives in the database folder of --game");
    return mounted;
}

void at_end(void (*run)()) { g_at_end.push_back(run); }

static void remove_scratch_path()
{
    std::error_code error;
    fs::current_path(fs::temp_directory_path(), error);
    fs::remove_all(scratch_path(), error);
}

static void leave_nothing_behind()
{
    for (const auto run : g_at_end)
        run();
    if (g_file_system)
        FS._destroy();
    remove_scratch_path();
}

// The engine stopped on a fatal error: what it said last is the answer, with no report and no dialog.
[[noreturn]] static void stopped(const std::string& reason)
{
    for (const std::string& line : g_log)
        printf("    %s\n", line.c_str());
    printf("    the engine stopped: %s\n", reason.c_str());
    fflush(stdout);
    remove_scratch_path();
    Platform::end_process(broken);
}

static constexpr Platform::FaultHandlers stops{
    [](Platform::Fault& fault) {
        const Platform::Cause cause = Platform::cause_of(fault);
        if (!cause.asked)
        {
            g_log.emplace_back("the stack:");
            for (const xr_string& line : BuildStackTrace(fault, 64))
                g_log.emplace_back(line.c_str());
        }
        stopped(cause.asked ? "it said why" : std::format("the fault {:#x}", cause.code));
    },
    [](pcstr reason, pcstr expression, pcstr function, pcstr file, int line) {
        xrDebug::LogStackTrace("the stack:");
        stopped(std::format("{} {} in {}, {}:{}", reason, expression ? expression : "", function, file, line));
    },
    [](size_t bytes) { stopped(std::format("no memory for {} bytes", bytes)); },
};

// (The line ends of a golden are those of the working copy: they are nobody's result.)
static std::string without_returns(std::string text)
{
    std::erase(text, '\r');
    return text;
}

static bool read_golden(const char* name, std::string& text)
{
    std::ifstream file(golden_folder() + "/" + name, std::ios::binary);
    if (!file)
        return fail(name, 0, "the golden is recorded", "run with --record"), false;
    text = without_returns({std::istreambuf_iterator<char>(file), {}});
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
    for (std::istringstream lines(without_returns(text)); std::getline(lines, line);)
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

// A word that starts with ~ is a hash of the bits of floating point numbers.
static std::string without_bits(const std::string& line) { return std::regex_replace(line, std::regex("~\\w+"), "~"); }

void golden(const char* name, const std::string& text)
{
    const std::string path = golden_folder() + "/" + name;
    if (g_record)
    {
        fs::create_directories(fs::path(path).parent_path());
        std::ofstream(path, std::ios::binary) << text;
        return;
    }
    std::string recorded;
    if (!read_golden(name, recorded))
        return;
    std::istringstream expected(recorded), actual(without_returns(text));
    std::string a, b;
    for (int line = 1;; ++line)
    {
        const bool has_a = bool(std::getline(expected, a)), has_b = bool(std::getline(actual, b));
        if (!has_a && !has_b)
            return;
        if (has_a != has_b || (a != b && (same_maths || without_bits(a) != without_bits(b))))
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
    const int code = Platform::run_command(command, text);
    ended = code == 0 || code == 1 || code == all_skipped;
    if (!ended)
        text += std::format("    the suite ended with the code {:#x}\n", unsigned(code));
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
        const bool counted = r.ended && scan(r.text.c_str() + last, of.run, " tests,", of.failed, " failed,", of.skipped, " skipped") == 3;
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
    g_program = std::filesystem::absolute(argv[0]).string();
    if (argc > 2 && !strcmp(argv[1], "--as"))
    {
        for (const Role* role = g_first_role; role; role = role->next)
            if (!strcmp(role->name, argv[2]))
                return role->run(argc - 3, argv + 3);
        return broken;
    }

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
            g_game = fs::absolute(argv[++i]).string();
        else if (a == "--path-log" && i + 1 < argc)
            g_path_log = fs::absolute(argv[++i]).string();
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
    Platform::set_variable("GRIZZLY_UNATTENDED", "1");
    std::thread([] {
        std::this_thread::sleep_for(LONGEST_SUITE);
        printf("    a suite ends within %d minutes: this one hangs\n", int(LONGEST_SUITE.count()));
        fflush(stdout);
        Platform::end_process(broken);
    }).detach();
    fs::current_path(scratch_path());
    SetLogCB(LogCallback([](void*, const char* line) {
        if (g_print_log)
            printf("    %s\n", line), fflush(stdout);
        g_log.emplace_back(line);
        if (g_log.size() > 40)
            g_log.pop_front();
    }, nullptr));
    xrDebug::Initialize("");
    XMS::Install();
    Core.Initialize("GrizzlyTests", "", false);
    Platform::set_fault_handlers(&stops);
    const int code = read_engine_data() ? run_here(chosen) : broken;
    fflush(stdout);
    leave_nothing_behind();
    // (The modules' statics were never started as a game: their destructors are not run.)
    Platform::end_process(code);
}
} // namespace tests

int main(int argc, char** argv)
{
    // The reporter of a test of failures is this program too, as the game's is the game.
    int code = 0;
    return CrashReporter::Serve(code) ? code : tests::run(argc, argv);
}
