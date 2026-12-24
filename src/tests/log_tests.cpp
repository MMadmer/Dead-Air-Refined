// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The log: a line said by any thread is once and whole in the file, in the console's part and where the reporter reads it.
#include "xrCore/xrCore.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Platform/Thread.h"

#include "check.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

namespace
{
std::string log_file(const char* extension)
{
    std::string text;
    for (const auto& entry : std::filesystem::directory_iterator(tests::scratch_path() / "appdata" / "logs"))
        if (entry.path().extension() == extension)
        {
            std::ifstream file(entry.path(), std::ios::binary);
            text.assign(std::istreambuf_iterator(file), {});
        }
    return text;
}

// What the reporter goes by: the file is the stream from its first byte on.
bool file_has_everything(const std::string& file)
{
    const LogEnd& end = CrashReporter::LogMemory();
    return end.written - end.file_start == file.size();
}
} // namespace

TEST(log, every_line_of_every_thread_is_there_once_and_whole)
{
    tests::start_file_system();
    constexpr int threads = 8, lines = 4000; // ten times what the ring holds
    {
        std::vector<std::jthread> speakers;
        for (int thread = 0; thread < threads; ++thread)
            speakers.emplace_back([thread] {
                for (int line = 0; line < lines; ++line)
                    Msg("speaker %d says %d%*s", thread, line, 40 + line % 60, ".");
            });
    }
    const std::string longest = "longest " + std::string(std::size(CrashReporter::LogMemory().bytes) + 5000, 'x');
    Msg("%s", longest.c_str());
    FlushLog();

    const std::string file = log_file(".log");
    CHECK(file_has_everything(file), "%zu bytes in the file", file.size());
    int next[threads]{}, wrong = 0;
    size_t whole = 0;
    for (size_t at = 0, end; (end = file.find("\r\n", at)) != file.npos; at = end + 2)
    {
        const std::string line = file.substr(at, end - at);
        int thread, number;
        if (std::sscanf(line.c_str(), "speaker %d says %d", &thread, &number) == 2)
            wrong += number != next[thread]++ || line.back() != '.';
        whole += line == longest;
    }
    CHECK(!wrong, "%d lines out of their order", wrong);
    CHECK(whole == 1);
    for (const int count : next)
        CHECK(count == lines, "%d lines", count);

    xr_vector<xr_string> last;
    ReadLogLines(LogLineCount() - 1, 10, last);
    CHECK(last.size() == 1 && last[0] == longest.c_str());
    ClearLogLines();
    CHECK(!LogLineCount());
}

TEST(log, a_line_is_told_with_its_thread_and_its_time)
{
    Msg("the first of these");
    const size_t before = LogLineCount();
    Msg("the second");
    std::string second;
    std::thread([&second] {
        Platform::set_thread_name("Speaker");
        Msg("said beside it");
        Msg("and said again");
        second = std::format(", Speaker {}", Platform::thread_id());
    }).join();
    Msg("the last");

    // Whatever the time that passed: before the words of another thread stands who speaks.
    xr_vector<xr_string> lines;
    ReadLogLines(before, 100, lines);
    const auto said = [&lines](const pcstr text) {
        return size_t(std::ranges::find(lines, xr_string(text)) - lines.begin());
    };
    const auto stamped = [&lines](const size_t line, const std::string& with) {
        return line && line < lines.size() && lines[line - 1].starts_with("[time] ") && lines[line - 1].ends_with(with.c_str());
    };
    CHECK(said("the second") < said("said beside it") && said("and said again") < said("the last"));
    CHECK(stamped(said("said beside it"), second));
    CHECK(stamped(said("the last"), std::format(" {}", Platform::thread_id())));
}

TEST(log, a_message_of_several_lines_is_heard_line_by_line)
{
    static std::vector<std::string> heard;
    const LogCallback before = SetLogCB({[](void*, pcstr line) { heard.emplace_back(line); }, nullptr});
    Log("first\n\nthird\n");
    SetLogCB(before);
    CHECK(heard == std::vector<std::string>({"first", " ", "third", ""}));
}

TEST(log, the_log_of_the_run_before_is_kept)
{
    tests::start_file_system();
    Msg("said in the first run");
    CloseLog();
    Msg("said before there is a file");
    CreateLog();
    Msg("said in the second run");
    FlushLog();
    const std::string file = log_file(".log");
    CHECK(log_file(".bkp").ends_with("said in the first run\r\n"));
    CHECK(file.find("first run") == file.npos);
    CHECK(file.find("said before there is a file\r\n") < file.find("said in the second run\r\n"));
    CHECK(file_has_everything(file));
}

// What a message costs the thread that says it: alone, beside three others, and beside more than ever speak at once - the
// sixteen show what the lock costs when all of them want it.
TEST(log_bench, a_message)
{
    tests::start_file_system();
    constexpr int lines = 20000;
    for (const int threads : {1, 4, 16})
    {
        std::vector<std::vector<double>> times(threads);
        {
            std::vector<std::jthread> speakers;
            for (std::vector<double>& own : times)
                speakers.emplace_back([&own] {
                    own.reserve(lines);
                    for (int line = 0; line < lines; ++line)
                    {
                        const tests::Stopwatch watch;
                        Msg("* a line of the usual length, number %d of %d", line, lines);
                        own.push_back(watch.ms() * 1000.);
                    }
                });
        }
        std::vector<double> all;
        for (const std::vector<double>& own : times)
            all.insert(all.end(), own.begin(), own.end());
        std::ranges::sort(all);
        printf("    %2d threads: a message %.2f us, one of a hundred over %.2f, the slowest %.1f\n", threads,
            all[all.size() / 2], all[all.size() * 99 / 100], all.back());
        FlushLog();
        ClearLogLines();
    }
}
