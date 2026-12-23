#include "stdafx.h"

#include <ctime>
#include "log.h"
#include "xrCore/Threading/Lock.hpp"

bool LogExecCB = true;
string_path log_file_name{};
bool no_log = true;
Lock logCS;
static xr_vector<xr_string> LogFile; // under logCS
LogCallback LogCB = nullptr;

bool ForceFlushLog = false;
IWriter* LogWriter = nullptr;

void FlushLog()
{
    if (no_log)
        return;

    ScopeLock scope{ &logCS };
    if (LogWriter)
        LogWriter->flush();
}

void AddOne(pcstr split)
{
    ScopeLock scope{ &logCS };

    // IsDebuggerPresent is a PEB flag read - cheap enough per line, and keeps attach-later working.
    if (IsDebuggerPresent())
    {
        OutputDebugString(split);
        OutputDebugString("\n");
    }

    // The console reads the tail of this buffer, not the whole session; left unbounded it grew by
    // megabytes an hour.
    // Trim in blocks: head-erase is O(size), and a one-element trim per call turns every Msg()
    // after the cap into a 40k-element shuffle under this lock for the rest of the session.
    constexpr size_t log_lines_kept = 40000;
    constexpr size_t log_trim_block = 4000;
    if (LogFile.size() >= log_lines_kept + log_trim_block)
        LogFile.erase(LogFile.begin(), LogFile.begin() + (LogFile.size() - log_lines_kept));
    LogFile.push_back(split);

    // exec CallBack
    if (LogExecCB && LogCB)
        LogCB(split);

    if (LogWriter)
    {
        LogWriter->w_printf("%s\r\n", split);

        if (ForceFlushLog)
            FlushLog();
    }
}

void Log(pcstr s)
{
    int i, j;

    const u32 length = xr_strlen(s);
    // Callers are not bounded: shader-compiler error blobs and script dumps arrive here raw, and a
    // 100+ KB alloca on a failure path is a stack overflow waiting on the worst day. Spill to heap.
    constexpr u32 stack_split_cap = 16384;
    xr_vector<char> heap_split;
    pstr split;
    if (length + 1 > stack_split_cap)
    {
        heap_split.resize(length + 1);
        split = heap_split.data();
    }
    else
        split = static_cast<pstr>(xr_alloca((length + 1) * sizeof(char)));
    for (i = 0, j = 0; s[i] != 0; i++)
    {
        if (s[i] == '\n')
        {
            split[j] = 0; // end of line
            if (split[0] == 0)
            {
                split[0] = ' ';
                split[1] = 0;
            }
            AddOne(split);
            j = 0;
        }
        else
        {
            split[j++] = s[i];
        }
    }
    split[j] = 0;
    AddOne(split);
}

void __cdecl Msg(pcstr format, ...)
{
    va_list mark;
    string2048 buf;
    va_start(mark, format);
    const int sz = std::vsnprintf(buf, sizeof(buf) - 1, format, mark);
    buf[sizeof(buf) - 1] = 0;
    va_end(mark);
    if (sz)
        Log(buf);
}

void Log(pcstr msg, pcstr dop)
{
    if (!dop)
    {
        Log(msg);
        return;
    }

    const u32 buffer_size = (xr_strlen(msg) + 1 + xr_strlen(dop) + 1) * sizeof(char);
    // Same unbounded-input concern as Log(pcstr): this path feeds raw D3D error blobs.
    if (buffer_size > 16384)
    {
        xr_string buf{ msg };
        buf += ' ';
        buf += dop;
        Log(buf.c_str());
        return;
    }
    pstr buf = static_cast<pstr>(xr_alloca(buffer_size));
    strconcat(buffer_size, buf, msg, " ", dop);
    Log(buf);
}

void Log(pcstr msg, int dop)
{
    const u32 buffer_size = (xr_strlen(msg) + 1 + 11 + 1) * sizeof(char);
    pstr buf = static_cast<pstr>(xr_alloca(buffer_size));

    xr_sprintf(buf, buffer_size, "%s %i", msg, dop);
    Log(buf);
}

void Log(pcstr msg, unsigned int dop)
{
    const u32 buffer_size = (xr_strlen(msg) + 1 + 10 + 1) * sizeof(char);
    pstr buf = static_cast<pstr>(xr_alloca(buffer_size));

    xr_sprintf(buf, buffer_size, "%s %u", msg, dop);
    Log(buf);
}

void Log(pcstr msg, long dop)
{
    const u32 buffer_size = (xr_strlen(msg) + 1 + 64 + 1) * sizeof(char);
    pstr buf = static_cast<pstr>(xr_alloca(buffer_size));

    xr_sprintf(buf, buffer_size, "%s %li", msg, dop);
    Log(buf);
}

void Log(pcstr msg, unsigned long dop)
{
    const u32 buffer_size = (xr_strlen(msg) + 1 + 64 + 1) * sizeof(char);
    pstr buf = static_cast<pstr>(xr_alloca(buffer_size));

    xr_sprintf(buf, buffer_size, "%s %lu", msg, dop);
    Log(buf);
}

void Log(pcstr msg, long long dop)
{
    const u32 buffer_size = (xr_strlen(msg) + 1 + 64 + 1) * sizeof(char);
    pstr buf = static_cast<pstr>(xr_alloca(buffer_size));

    xr_sprintf(buf, buffer_size, "%s %lli", msg, dop);
    Log(buf);
}

void Log(pcstr msg, unsigned long long dop)
{
    const u32 buffer_size = (xr_strlen(msg) + 1 + 64 + 1) * sizeof(char);
    pstr buf = static_cast<pstr>(xr_alloca(buffer_size));

    xr_sprintf(buf, buffer_size, "%s %llu", msg, dop);
    Log(buf);
}

void Log(pcstr msg, float dop)
{
    // actually, float string representation should be no more, than 40 characters,
    // but we will count with slight overhead
    const u32 buffer_size = (xr_strlen(msg) + 1 + 64 + 1) * sizeof(char);
    pstr buf = static_cast<pstr>(xr_alloca(buffer_size));

    xr_sprintf(buf, buffer_size, "%s %f", msg, dop);
    Log(buf);
}

void Log(pcstr msg, const Fvector& dop)
{
    const u32 buffer_size = (xr_strlen(msg) + 2 + 3 * (64 + 1) + 1) * sizeof(char);
    pstr buf = static_cast<pstr>(xr_alloca(buffer_size));

    xr_sprintf(buf, buffer_size, "%s (%f,%f,%f)", msg, VPUSH(dop));
    Log(buf);
}

void Log(pcstr msg, const Fmatrix& dop)
{
    const u32 buffer_size = (xr_strlen(msg) + 2 + 4 * (4 * (64 + 1) + 1) + 1) * sizeof(char);
    pstr buf = static_cast<pstr>(xr_alloca(buffer_size));

    xr_sprintf(buf, buffer_size, "%s:\n%f,%f,%f,%f\n%f,%f,%f,%f\n%f,%f,%f,%f\n%f,%f,%f,%f\n", msg, dop.i.x, dop.i.y,
        dop.i.z, dop._14_, dop.j.x, dop.j.y, dop.j.z, dop._24_, dop.k.x, dop.k.y, dop.k.z, dop._34_, dop.c.x, dop.c.y,
        dop.c.z, dop._44_);
    Log(buf);
}

void LogWinErr(pcstr msg, long err_code) { Msg("%s: %s", msg, xrDebug::ErrorToString(err_code)); }
LogCallback SetLogCB(const LogCallback& cb)
{
    ScopeLock scope{ &logCS };
    const LogCallback result = LogCB;
    LogCB = cb;
    return (result);
}

pcstr log_name() { return (log_file_name); }

size_t LogLineCount()
{
    ScopeLock scope{ &logCS };
    return LogFile.size();
}

void ReadLogLines(size_t first, size_t count, xr_vector<xr_string>& lines)
{
    ScopeLock scope{ &logCS };
    first = std::min(first, LogFile.size());
    lines.assign(LogFile.begin() + first, LogFile.begin() + first + std::min(count, LogFile.size() - first));
}

void ClearLogLines()
{
    ScopeLock scope{ &logCS };
    LogFile.clear();
}

void CreateLog(bool nl)
{
    no_log = nl;

    const bool unique_logs = strstr(Core.Params, "-unique_logs");

    if (unique_logs)
    {
        string32 TimeBuf;
        using namespace std::chrono;
        const auto now = system_clock::now();
        const auto time = system_clock::to_time_t(now);
        std::strftime(TimeBuf, sizeof(TimeBuf), "%d-%m-%y_%H-%M-%S", std::localtime(&time));
        strconcat(log_file_name, Core.ApplicationName, "_", Core.UserName, "_", TimeBuf, ".log");
    }
    else
    {
        strconcat(log_file_name, Core.ApplicationName, "_", Core.UserName, ".log");
    }

    if (FS.path_exist("$logs$"))
        FS.update_path(log_file_name, "$logs$", log_file_name);

    if (no_log)
        return;

    if (!unique_logs)
    {
        // Alun: Backup existing log
        const xr_string backup_logFName = xr_path_with_extension(log_file_name, ".bkp");
        FS.file_rename(log_file_name, backup_logFName.c_str(), true);
        //-Alun
    }

    if (const auto w = FS.w_open(log_file_name))
    {
        ScopeLock scope{ &logCS };
        for (const xr_string& line : LogFile)
            w->w_printf("%s\r\n", line.c_str());
        w->flush();
        LogWriter = w;
    }

    if (strstr(Core.Params, "-force_flushlog"))
        ForceFlushLog = true;
}

void CloseLog()
{
    FlushLog();

    ScopeLock scope{ &logCS };
    if (LogWriter)
        FS.w_close(LogWriter);

    LogFile.clear();
}
