// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Debug/StackTrace.h"
#include "xrCore/Platform/Fault.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Platform/Thread.h"
#include "xrCore/Threading/Lock.hpp"

#include "tests/check.h"

#include <contrib/minizip/unzip.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <map>
#include <thread>
#include <vector>

// This program starts itself to die in every way a game does, and reads what its reporter made of it.
namespace
{
namespace fs = std::filesystem;
using namespace std::chrono_literals;

constexpr const char* LAST_WORDS = "the last words before the end";

volatile int g_deepest = -1;

int endless(int depth)
{
    volatile char eaten[4096]{};
    eaten[0] = static_cast<char>(depth);
    return depth == g_deepest ? 0 : endless(depth + 1) + eaten[0];
}

void write_nowhere() { *reinterpret_cast<volatile int*>(0x10) = 1; }

void break_heap()
{
    // The runtime's own, which is the system's heap.
    void* volatile twice = std::malloc(64);
    std::free(twice);
    std::free(twice);
}

// The system ends the program, and no code of it is told.
void end_past_every_handler()
{
#ifdef _WIN32
    __fastfail(7); // FAST_FAIL_FATAL_APP_EXIT
#else
    std::signal(SIGSEGV, SIG_DFL);
    write_nowhere();
#endif
}

// Two threads fail at the same moment: one of them is told of, and the other does not cut that short.
void fail_together()
{
    std::atomic<int> ready{0};
    const auto fail = [&]
    {
        xrDebug::OnThreadSpawn();
        ++ready;
        while (ready.load() != 2)
            ;
        write_nowhere();
    };
    std::thread one(fail), two(fail);
    one.join();
    two.join();
}

// The main thread waits for a lock that another holds.
void freeze()
{
    static Lock lock;
    std::atomic<bool> held{false}, done{false};
    std::thread holder([&]
    {
        Platform::set_thread_name("Holder");
        ScopeLock scope(&lock);
        held.store(true);
        while (!done.load())
            std::this_thread::sleep_for(1ms);
    });
    while (!held.load())
        std::this_thread::sleep_for(1ms);
    const u32 main = Platform::thread_id();
    std::thread watchdog([&]
    {
        std::this_thread::sleep_for(200ms);
        CrashReporter::WriteHang(main, 15000);
        done.store(true);
    });
    {
        ScopeLock scope(&lock);
    }
    watchdog.join();
    holder.join();
}

void report_and_go_on()
{
    if (!CrashReporter::BeginSession())
        Platform::end_process(4);
    while (CrashReporter::GetSession() == CrashReporter::Session::Writing)
        std::this_thread::sleep_for(1ms);
    if (CrashReporter::GetSession() != CrashReporter::Session::Written || !*CrashReporter::LatestReportPath())
        Platform::end_process(5);
}

struct Way
{
    const char* name;
    void (*go)();
};
constexpr Way ways[]{
    {"access", &write_nowhere},
    {"overflow", [] { endless(0); }},
    {"together", &fail_together},
    {"past_handlers", &end_past_every_handler},
    {"heap", &break_heap},
    {"abort", [] { std::abort(); }},
    {"thread", [] {
        std::thread([] {
            xrDebug::OnThreadSpawn();
            endless(0);
        }).join();
    }},
    {"killed", [] { Platform::end_process(1); }},
    {"hang", &freeze},
    {"session", &report_and_go_on},
    {"nothing", [] {}},
};

int die(int argc, char** argv)
{
    if (argc != 2)
        return 3;
    fs::current_path(argv[1]);
    Platform::set_variable("GRIZZLY_UNATTENDED", "1");
    xrDebug::Initialize("-silent_error_mode");
    Core.Initialize("GrizzlyTests", "", false);
    CrashReporter::Start();
    CrashReporter::SetLocation("nowhere");
    CrashReporter::SetDevices(std::array{CrashDevice{"gamepad", "ps5", true, 1000.f, 7, 0.5f, 2.f}});
    Msg("the folder is %s", argv[1]);
    Msg("%s", LAST_WORDS);
    for (const Way& way : ways)
        if (!strcmp(way.name, argv[0]))
            way.go();
    xrDebug::Finalize();
    Platform::end_process(0);
}
const tests::Role dying{"dying", &die};

using Report = std::map<std::string, std::string>; // the files by their names

Report open_report(const fs::path& path)
{
    Report report;
    const unzFile archive = unzOpen64(path.string().c_str());
    if (!archive)
        return report;
    for (int at = unzGoToFirstFile(archive); at == UNZ_OK; at = unzGoToNextFile(archive))
    {
        unz_file_info64 info{};
        char name[256]{};
        if (unzGetCurrentFileInfo64(archive, &info, name, sizeof(name) - 1, nullptr, 0, nullptr, 0) != UNZ_OK ||
            unzOpenCurrentFile(archive) != UNZ_OK)
            break;
        std::string bytes(static_cast<size_t>(info.uncompressed_size), '\0');
        const int read = unzReadCurrentFile(archive, bytes.data(), static_cast<unsigned>(bytes.size()));
        if (unzCloseCurrentFile(archive) == UNZ_OK && read == static_cast<int>(bytes.size()))
            report.emplace(name, std::move(bytes));
    }
    unzClose(archive);
    return report;
}

struct End
{
    unsigned code;
    std::vector<fs::path> reports;
    std::string folder;
};

End die_by(const char* way, const bool reported)
{
    const fs::path folder = tests::scratch_path() / "crash" / way;
    fs::create_directories(folder);
    End end{0, {}, folder.string()};
    std::string printed;
    end.code = static_cast<unsigned>(
        Platform::run_command(std::format("\"{}\" --as dying {} \"{}\"", tests::this_program(), way, end.folder), printed));

    // The reporter of a process that ended by itself writes after its end; one that has nothing to write is given a second.
    const double most = reported ? 60'000 : 1'000;
    const tests::Stopwatch watch;
    do
    {
        end.reports.clear();
        std::error_code error;
        for (const fs::directory_entry& file : fs::directory_iterator(folder / "session_reports", error))
            if (file.path().extension() == ".zip" && file.path().string().find(".tmp") == std::string::npos)
                end.reports.push_back(file.path());
        std::this_thread::sleep_for(50ms);
    } while (end.reports.empty() && watch.ms() < most);
    CHECK(end.reports.size() == size_t(reported), "%s: %zu reports, the code is %#x: %s", way, end.reports.size(), end.code, printed.c_str());
    return end;
}

bool says(const std::string& text, const std::string& what) { return text.find(what) != std::string::npos; }

// What every report holds, whatever it is about.
Report report_of(const End& end, const char* way, const char* prefix, const char* type)
{
    if (end.reports.empty())
        return {};
    const fs::path& path = end.reports.front();
    CHECK(path.filename().string().starts_with(prefix), "%s: %s", way, path.filename().string().c_str());
    Report report = open_report(path);
    const std::string& manifest = report["report.json"];
    CHECK(says(manifest, "\"schema\":\"dead-air-refined.session-report/1\""), "%s: %s", way, manifest.substr(0, 200).c_str());
    CHECK(says(manifest, std::format("\"type\":\"{}\"", type)), "%s", way);
    CHECK(says(manifest, "\"location\":\"nowhere\""), "%s", way);
    CHECK(says(manifest, "\"devices\":[{\"kind\":\"gamepad\",\"state\":\"ps5\",\"used\":true,\"readings_per_second\":1000.000,"),
        "%s", way);
    CHECK(says(report["session.log"], LAST_WORDS), "%s: the log has its end", way);
    CHECK(!says(report["session.log"], end.folder), "%s: a folder is nobody's to know", way);
    return report;
}

// AddressSanitizer takes the faults of a process before the engine hears of them.
#ifdef __SANITIZE_ADDRESS__
constexpr bool faults_are_ours = false;
#else
constexpr bool faults_are_ours = true;
#endif

void check_crash(const char* way, const char* exception, const bool by_itself = false)
{
    if (!faults_are_ours)
        return tests::skip("the sanitizer reports the faults itself");
    const End end = die_by(way, true);
    CHECK(end.code, "%s: it ends with a failure", way);
    Report report = report_of(end, way, "dar-report-crash-", "crash");
    const std::string& manifest = report["report.json"];
    if (exception)
        CHECK(says(manifest, std::format("\"exception_name\":\"{}\"", exception)), "%s: %s", way,
            manifest.substr(std::min(manifest.find("\"crash\""), manifest.size()), 300).c_str());
    if (by_itself)
    {
        CHECK(says(manifest, "\"dump\":null"), "%s", way);
        CHECK(says(report["session.log"], "the process ended by itself"), "%s", way);
        return;
    }
    CHECK(report["session.dmp"].starts_with("MDMP"), "%s: a dump", way);
    CHECK(says(manifest, "\"stack\":[{\"module\":\""), "%s: a stack", way);
    CHECK(says(report["session.log"], "stack trace:"), "%s: the log has the stack", way);
}
} // namespace

TEST(crash, a_write_to_nowhere_is_reported) { check_crash("access", "access_violation"); }
TEST(crash, a_spent_stack_is_reported) { check_crash("overflow", "stack_overflow"); }
TEST(crash, a_spent_stack_of_a_worker_is_reported) { check_crash("thread", "stack_overflow"); }
TEST(crash, an_abort_is_reported) { check_crash("abort", nullptr); }
TEST(crash, two_failures_at_once_are_one_report) { check_crash("together", "access_violation"); }

TEST(crash, an_end_past_every_handler_is_reported_from_outside)
{
#ifdef _WIN32
    check_crash("past_handlers", "fast_fail", true);
#else
    check_crash("past_handlers", "access_violation", true);
#endif
}

TEST(crash, a_broken_heap_is_reported)
{
    if (!faults_are_ours)
        return tests::skip("the sanitizer reports the faults itself");
    const End end = die_by("heap", true);
    Report report = report_of(end, "heap", "dar-report-crash-", "crash");
#ifdef _WIN32
    CHECK(says(report["report.json"], "\"exception_name\":\"heap_corruption\""));
#else
    CHECK(says(report["session.log"], "application is aborting"));
#endif
}

TEST(crash, an_end_that_is_no_failure_is_not_reported)
{
    CHECK(die_by("killed", false).code == 1);
    CHECK(die_by("nothing", false).code == 0);
}

TEST(crash, a_freeze_says_who_waits_for_whom)
{
    const End end = die_by("hang", true);
    CHECK(end.code == 0, "%#x", end.code);
    Report report = report_of(end, "hang", "dar-report-hang-", "hang");
    const std::string& log = report["session.log"];
    CHECK(says(log, "! [watchdog] no frame for 15 s"));
    const size_t waits = log.find("waits for a lock of thread");
    CHECK(waits != log.npos && log.find("\"Holder\"", waits) < log.find('\n', waits));
    CHECK(says(log, "the main thread"));
}

TEST(crash, a_running_game_is_reported_and_goes_on)
{
    const End end = die_by("session", true);
    CHECK(end.code == 0, "%#x", end.code);
    Report report = report_of(end, "session", "dar-report-session-", "manual");
    CHECK(says(report["report.json"], "\"crash\":null"));
}
