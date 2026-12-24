// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The log: a line said by any thread is once and whole in the file, in the console's part and where the reporter reads it.
#include "xrCore/xrCore.h"
#include "xrCore/Debug/CrashReport.h"

#include "check.h"

#include <cstdio>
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
