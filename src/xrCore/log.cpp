#include "stdafx.h"

#include "log.h"

#include "xrCore/Debug/CrashReport.h"
#include "xrCore/DiskFiles.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Platform/Thread.h"
#include "xrCore/Threading/Lock.hpp"
#include "xrCore/Threading/ThreadUtil.h"

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstring>
#include <ctime>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>

// A message costs its caller the formatting, a short lock and a copy into the ring of LogEnd. From there the text goes into
// the story, which the console shows and the file is written from. A thread of its own writes the file: it sleeps on the
// disk, and it works before the scheduler does, after it and beside a program that hangs. The reporter reads the ring from
// outside, so no end of the program costs a line (docs/dead-air/DIAGNOSTIC_REPORTS.md, "The log").
//
// The locks in the order they are taken: s_file_lock, s_end_lock, the story's.
namespace
{
// The console's part of the story is cut in blocks: every cut moves what is left.
constexpr size_t LinesKept = 40000;
constexpr size_t LinesCut = 4000;
constexpr size_t PageBytes = 64 * 1024;
// How long the writer rests after a write. The first line after a rest is written at once.
constexpr u32 WriterRest = 20;
constexpr std::chrono::milliseconds TimeTold{100};
constexpr int OlderLogs = 5;
constexpr std::string_view LineEnd = "\r\n";

// What was said, as the file has it: text in pages by its place in the stream of all bytes since the start.
class Story
{
    struct Page
    {
        char text[PageBytes];
    };
    struct Line
    {
        u64 at;
        size_t size;
    };
    static constexpr u64 NoFile = ~0ull;

    Lock m_lock;
    xr_vector<xr_unique_ptr<Page>> m_pages;
    u64 m_first_page{}; // the number of m_pages[0]
    std::atomic<u64> m_end{};
    u64 m_line{};            // where the line begins that has no end yet
    xr_vector<Line> m_lines; // what the console shows
    u64 m_in_file = NoFile;  // the file has everything before it

    char* text(const u64 at) const { return m_pages[size_t(at / PageBytes - m_first_page)]->text + at % PageBytes; }
    u64 shown_from() const { return m_lines.empty() ? m_line : m_lines.front().at; }

    void forget()
    {
        const u64 needed = std::min(shown_from(), m_in_file);
        size_t pages = 0;
        while (pages < m_pages.size() && (m_first_page + pages + 1) * PageBytes <= needed)
            ++pages;
        m_pages.erase(m_pages.begin(), m_pages.begin() + pages);
        m_first_page += pages;
    }

public:
    // What came before it may be written over in the ring.
    u64 end() const { return m_end.load(std::memory_order_acquire); }

    // Takes what has come into the ring. Memory alone: a producer that finds the ring full does it itself.
    void take(const LogEnd& ring)
    {
        ScopeLock scope(&m_lock);
        const u64 written = ring.written.load(std::memory_order_acquire);
        for (u64 at = end(); at != written;)
        {
            const size_t from = size_t(at % std::size(ring.bytes)), to = size_t(at % PageBytes);
            const size_t count = std::min({size_t(written - at), std::size(ring.bytes) - from, PageBytes - to});
            if (!to)
            {
                if (m_pages.empty())
                    m_first_page = at / PageBytes;
                m_pages.push_back(xr_make_unique<Page>());
            }
            char* const part = text(at);
            std::memcpy(part, ring.bytes + from, count);
            for (const char *next = part, *const stop = part + count;
                 (next = static_cast<const char*>(std::memchr(next, '\n', size_t(stop - next))));)
            {
                const u64 line_end = at + (++next - part);
                m_lines.push_back({m_line, size_t(line_end - m_line - LineEnd.size())});
                m_line = line_end;
            }
            at += count;
            m_end.store(at, std::memory_order_release);
        }
        if (m_lines.size() >= LinesKept + LinesCut)
            m_lines.erase(m_lines.begin(), m_lines.end() - LinesKept);
        forget();
    }

    size_t lines()
    {
        ScopeLock scope(&m_lock);
        return m_lines.size();
    }

    void read(size_t first, size_t count, xr_vector<xr_string>& lines)
    {
        ScopeLock scope(&m_lock);
        first = std::min(first, m_lines.size());
        count = std::min(count, m_lines.size() - first);
        lines.resize(count);
        for (size_t i = 0; i < count; ++i)
        {
            const Line& line = m_lines[first + i];
            lines[i].clear();
            for (size_t done = 0; done < line.size;)
            {
                const u64 at = line.at + done;
                const size_t part = std::min(line.size - done, PageBytes - size_t(at % PageBytes));
                lines[i].append(text(at), part);
                done += part;
            }
        }
    }

    void clear_lines()
    {
        ScopeLock scope(&m_lock);
        m_lines.clear();
        forget();
    }

    // The place of the file's first byte.
    u64 open_file()
    {
        ScopeLock scope(&m_lock);
        return m_in_file = shown_from();
    }
    void close_file()
    {
        ScopeLock scope(&m_lock);
        m_in_file = NoFile;
    }
    // The next text the file lacks, as much as lies in one piece; it stays there until it is said to be in the file.
    std::string_view lacking()
    {
        ScopeLock scope(&m_lock);
        const u64 stop = end();
        if (m_in_file >= stop)
            return {};
        return {text(m_in_file), std::min(size_t(stop - m_in_file), PageBytes - size_t(m_in_file % PageBytes))};
    }
    void in_file(const size_t count)
    {
        ScopeLock scope(&m_lock);
        m_in_file += count;
    }
};

// Never destroyed: the statics of a program that ends still have something to say.
Story& story()
{
    static Story& kept = *xr_new<Story>();
    return kept;
}

Lock s_end_lock;
std::optional<std::chrono::steady_clock::time_point> s_start;
std::chrono::steady_clock::time_point s_time_told;
u32 s_speaker{}; // the thread of the last line

Lock s_file_lock;
std::FILE* s_file{};
string_path s_file_name{};
std::atomic<bool> s_written_through{}; // every message before it returns

Platform::Signal s_news, s_writer_gone;
std::atomic<bool> s_to_disk{};
std::atomic<u32> s_writer_leaves{};

Lock s_listener_lock;
LogCallback s_listener;
std::atomic<bool> s_listened{};

// Under s_end_lock.
void put(std::string_view bytes)
{
    LogEnd& ring = CrashReporter::LogMemory();
    u64 at = ring.written.load(std::memory_order_relaxed);
    while (!bytes.empty())
    {
        const size_t room = std::size(ring.bytes) - size_t(at - story().end());
        if (!room)
        {
            story().take(ring);
            continue;
        }
        const size_t place = size_t(at % std::size(ring.bytes));
        const size_t count = std::min({bytes.size(), room, std::size(ring.bytes) - place});
        std::memcpy(ring.bytes + place, bytes.data(), count);
        at += count;
        ring.written.store(at, std::memory_order_release);
        bytes.remove_prefix(count);
    }
}

// The time and the thread stand in lines of their own: tools and people know a line by its first characters. Under
// s_end_lock.
void tell_time_and_thread()
{
    const auto now = std::chrono::steady_clock::now();
    if (!s_start)
        s_start = now;
    const u32 speaker = Platform::thread_id();
    if (speaker == s_speaker && now - s_time_told < TimeTold)
        return;
    s_speaker = speaker;
    s_time_told = now;
    const u64 passed = u64(std::chrono::duration_cast<std::chrono::milliseconds>(now - *s_start).count());
    const pcstr name = Platform::given_thread_name();
    string128 line;
    xr_sprintf(line, "[time] %llu.%03u s, %s %u", passed / 1000, u32(passed % 1000), *name ? name : "thread", speaker);
    put(line);
    put(LineEnd);
}

// An empty line within a message is a blank.
template <typename Take>
void for_lines(std::string_view text, Take&& take)
{
    for (size_t end; (end = text.find('\n')) != text.npos; text.remove_prefix(end + 1))
        take(end ? text.substr(0, end) : " ");
    take(text);
}

// Hands everything said so far to the system: what ends the program takes none of it.
void write_out()
{
    story().take(CrashReporter::LogMemory());
    ScopeLock scope(&s_file_lock);
    if (!s_file)
        return;
    for (std::string_view text; !(text = story().lacking()).empty(); story().in_file(text.size()))
        std::fwrite(text.data(), 1, text.size(), s_file);
    std::fflush(s_file);
}

void write_behind()
{
    while (!s_writer_leaves.load(std::memory_order_acquire))
    {
        s_news.wait();
        write_out();
        if (s_to_disk.exchange(false))
            Platform::flush_to_disk(DiskName(s_file_name));
        Platform::wait(s_writer_leaves, 0, WriterRest);
    }
    s_writer_gone.raise();
}

void end_file()
{
    if (!s_file)
        return;
    s_writer_leaves.store(1, std::memory_order_release);
    Platform::wake_one(s_writer_leaves);
    s_news.raise();
    while (!s_writer_gone.wait())
        ;
    s_writer_leaves.store(0, std::memory_order_relaxed);

    write_out();
    ScopeLock scope(&s_file_lock);
    std::fclose(std::exchange(s_file, nullptr));
    story().close_file();
}

// The log of the last run is <name>.bkp, the one before it <name>.bkp2 and so on.
void keep_older_logs()
{
    const auto older = [](const int run) {
        string16 extension = ".log";
        if (run)
            xr_strcpy(extension, ".bkp");
        if (run > 1)
            xr_sprintf(extension, ".bkp%d", run);
        return xr_path_with_extension(s_file_name, extension);
    };
    // (There may be none yet.)
    for (int run = OlderLogs; run > 0; --run)
        std::ignore = Platform::rename(DiskName(older(run - 1).c_str()), DiskName(older(run).c_str()), true);
}
} // namespace

void FlushLog()
{
    write_out();
    s_to_disk.store(true);
    s_news.raise();
}

void Log(pcstr s)
{
    const std::string_view text = s;
    {
        ScopeLock scope(&s_end_lock);
        tell_time_and_thread();
        for_lines(text, [](const std::string_view line) {
            put(line);
            put(LineEnd);
        });
    }
    if (s_written_through.load(std::memory_order_relaxed))
        write_out();
    else
        s_news.raise();

    // (Asked every time: a debugger may come at any moment.)
    const bool debugged = Platform::debugger_present();
    if (!debugged && !s_listened.load(std::memory_order_acquire))
        return;
    ScopeLock scope(&s_listener_lock);
    for_lines(text, [debugged](const std::string_view part) {
        const xr_string line(part);
        if (debugged)
        {
            Platform::debugger_print(line.c_str());
            Platform::debugger_print("\n");
        }
        if (s_listener)
            s_listener(line.c_str());
    });
}

void Msg(pcstr format, ...)
{
    va_list mark;
    string2048 buf;
    va_start(mark, format);
    const int size = std::vsnprintf(buf, sizeof(buf), format, mark);
    va_end(mark);
    if (size < static_cast<int>(sizeof(buf)))
    {
        if (size)
            Log(buf);
        return;
    }

    xr_vector<char> whole(size_t(size) + 1);
    va_start(mark, format);
    std::vsnprintf(whole.data(), whole.size(), format, mark);
    va_end(mark);
    Log(whole.data());
}

void Log(pcstr msg, pcstr dop)
{
    if (dop)
        Msg("%s %s", msg, dop);
    else
        Log(msg);
}

void Log(pcstr msg, int dop) { Msg("%s %i", msg, dop); }
void Log(pcstr msg, unsigned int dop) { Msg("%s %u", msg, dop); }
void Log(pcstr msg, long dop) { Msg("%s %li", msg, dop); }
void Log(pcstr msg, unsigned long dop) { Msg("%s %lu", msg, dop); }
void Log(pcstr msg, long long dop) { Msg("%s %lli", msg, dop); }
void Log(pcstr msg, unsigned long long dop) { Msg("%s %llu", msg, dop); }
void Log(pcstr msg, float dop) { Msg("%s %f", msg, dop); }
void Log(pcstr msg, const Fvector& dop) { Msg("%s (%f,%f,%f)", msg, VPUSH(dop)); }

void Log(pcstr msg, const Fmatrix& dop)
{
    Msg("%s:\n%f,%f,%f,%f\n%f,%f,%f,%f\n%f,%f,%f,%f\n%f,%f,%f,%f\n", msg, dop.i.x, dop.i.y, dop.i.z, dop._14_, dop.j.x, dop.j.y,
        dop.j.z, dop._24_, dop.k.x, dop.k.y, dop.k.z, dop._34_, dop.c.x, dop.c.y, dop.c.z, dop._44_);
}

LogCallback SetLogCB(const LogCallback& cb)
{
    ScopeLock scope(&s_listener_lock);
    s_listened.store(cb, std::memory_order_release);
    return std::exchange(s_listener, cb);
}

size_t LogLineCount()
{
    story().take(CrashReporter::LogMemory());
    return story().lines();
}

void ReadLogLines(size_t first, size_t count, xr_vector<xr_string>& lines)
{
    story().take(CrashReporter::LogMemory());
    story().read(first, count, lines);
}

void ClearLogLines()
{
    story().take(CrashReporter::LogMemory());
    story().clear_lines();
}

void CreateLog(bool no_log)
{
    end_file();

    const bool unique_logs = strstr(Core.Params, "-unique_logs");
    if (unique_logs)
    {
        string32 TimeBuf;
        const std::tm local = Platform::local_time(std::time(nullptr));
        std::strftime(TimeBuf, sizeof(TimeBuf), "%d-%m-%y_%H-%M-%S", &local);
        strconcat(s_file_name, Core.ApplicationName, "_", Core.UserName, "_", TimeBuf, ".log");
    }
    else
        strconcat(s_file_name, Core.ApplicationName, "_", Core.UserName, ".log");

    if (FS.path_exist("$logs$"))
        FS.update_path(s_file_name, "$logs$", s_file_name);
    xr_strlwr(s_file_name);

    if (no_log)
        return;
    if (!unique_logs)
        keep_older_logs();

    VerifyPath(s_file_name);
    std::FILE* const file = Platform::open_file(DiskName(s_file_name), "wb");
    if (!file)
    {
        Msg("! The log has no file: '%s' is not made (%s)", s_file_name, Platform::error_text(Platform::last_error()).c_str());
        return;
    }
    {
        ScopeLock scope(&s_file_lock);
        s_file = file;
        CrashReporter::LogMemory().file_start.store(story().open_file(), std::memory_order_release);
    }
    CrashReporter::SetLogFile(s_file_name);
    s_written_through.store(strstr(Core.Params, "-force_flushlog"));
    Threading::RunThread("Log", &write_behind).detach();
    s_news.raise();
}

void CloseLog()
{
    end_file();
    ClearLogLines();
}
