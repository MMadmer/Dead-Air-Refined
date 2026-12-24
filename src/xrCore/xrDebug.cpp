#include "stdafx.h"
#pragma hdrstop

#include "xrDebug.h"
#include "Debug/CrashReport.h"
#include "Debug/StackTrace.h"
#include "Platform/Fault.h"
#include "Platform/System.h"
#include "os_clipboard.h"
#include "log.h"
#include "Threading/ScopeLock.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

// Nobody sits before a test or a script's run: a box would stand there for good. GRIZZLY_UNATTENDED says so, and the
// programs that such a run starts inherit it.
bool xrDebug::Unattended()
{
    const pcstr value = std::getenv("GRIZZLY_UNATTENDED");
    return value && *value && *value != '0';
}

AssertionResult xrDebug::ShowMessage(pcstr title, pcstr message, bool simpleMode)
{
    if (Unattended())
    {
        std::fprintf(stderr, "%s: %s\n", title, message);
        std::fflush(stderr);
        return simpleMode ? AssertionResult::ok : AssertionResult::abort;
    }

    void* const window = windowHandler ? windowHandler->GetApplicationWindowHandle() : nullptr;
    switch (Platform::show_failure(window, title, message, !simpleMode))
    {
    case Platform::Answer::ok: return AssertionResult::ok;
    case Platform::Answer::cancel: return AssertionResult::abort;
    case Platform::Answer::retry: return AssertionResult::tryAgain;
    case Platform::Answer::proceed: return AssertionResult::ignore;
    default: return simpleMode ? AssertionResult::ok : AssertionResult::undefined;
    }
}

SDL_AssertState SDLAssertionHandler(const SDL_AssertData* data,
    void* /*userdata*/)
{
    if (data->always_ignore)
        return SDL_ASSERTION_ALWAYS_IGNORE;

    static constexpr pcstr desc = "SDL assertion triggered";
    bool alwaysIgnore = false;

    const auto result = xrDebug::Fail(alwaysIgnore,
        { data->filename, data->linenum, data->function },
        data->condition, desc);

    switch (result)
    {
    case AssertionResult::ignore:
        return SDL_ASSERTION_ALWAYS_IGNORE;

    case AssertionResult::tryAgain:
        return SDL_ASSERTION_RETRY;

    case AssertionResult::abort:
        return SDL_ASSERTION_ABORT;

    case AssertionResult::undefined:
    case AssertionResult::ok:
    default:
        return SDL_ASSERTION_IGNORE;
    }
}

IWindowHandler* xrDebug::windowHandler = nullptr;
IUserConfigHandler* xrDebug::userConfigHandler = nullptr;
xrDebug::OutOfMemoryCallbackFunc xrDebug::OutOfMemoryCallback = nullptr;
bool xrDebug::ErrorAfterDialog = false;
bool xrDebug::ShowErrorMessage = true;
bool xrDebug::ShowStack = true;

Lock xrDebug::failLock;

void xrDebug::LogStackTraceOnce(const char* header)
{
    constexpr size_t most = 16;
    static Lock lock;
    static xr_set<size_t> told;
    const size_t place = StackTraceHash();
    {
        ScopeLock guard(&lock);
        if (told.size() >= most || !told.insert(place).second)
            return;
    }
    LogStackTrace(header);
}

void xrDebug::LogStackTrace(const char* header)
{
    xr_vector<xr_string> stackTrace = BuildStackTrace();
    Msg("%s", header);
    for (const auto& frame : stackTrace)
    {
        Msg("%s", frame.c_str());
    }
}

void xrDebug::LogStackTrace(const char* header, const Platform::ThreadState& thread)
{
    xr_vector<xr_string> stackTrace = BuildStackTrace(thread, 128);
    Msg("%s", header);
    for (const auto& frame : stackTrace)
        Msg("%s", frame.c_str());
}

static pcstr source_path_for_report(pcstr path)
{
    if (!path)
        return "<unknown>";

    // Preserve the repository-relative path without exposing the build machine root.
    if (pcstr source = strstr(path, "\\src\\"))
        return source + 1;
    if (pcstr source = strstr(path, "/src/"))
        return source + 1;

    pcstr fileName = path;
    for (pcstr cursor = path; *cursor; ++cursor)
    {
        if (*cursor == '\\' || *cursor == '/')
            fileName = cursor + 1;
    }
    return fileName;
}


namespace
{
// A report is written while the program fails: into a place of a fixed size, where what does not fit is cut.
class ReportText
{
    pstr m_end;
    size_t m_left;

public:
    ReportText(pstr buffer, size_t size) : m_end(buffer), m_left(size) { *buffer = 0; }

    void add(pcstr format, ...)
    {
        va_list args;
        va_start(args, format);
        const int length = std::vsnprintf(m_end, m_left, format, args);
        va_end(args);
        if (length <= 0)
            return;
        const size_t written = std::min<size_t>(length, m_left - 1);
        m_end += written;
        m_left -= written;
    }
};

constexpr char AssertionButtonsHelp[] =
    "\r\n"
    "Press CANCEL to abort execution\r\n"
    "Press TRY AGAIN to continue execution\r\n"
    "Press CONTINUE to continue execution and ignore all the errors of this type\r\n"
    "\r\n";
}

void xrDebug::GatherInfo(char* assertionInfo, size_t bufferSize, const ErrorLocation& loc, const char* expr,
                         const char* desc, const char* arg1, const char* arg2)
{
    if (!expr)
        expr = "<no expression>";
    const bool extendedDesc = desc && strchr(desc, '\n');
    pcstr prefix = "[error] ";
    ReportText report(assertionInfo, bufferSize);
    report.add("\nFATAL ERROR\n\n");
    report.add("%sExpression    : %s\n", prefix, expr);
    report.add("%sFunction      : %s\n", prefix, loc.Function);
    report.add("%sFile          : %s\n", prefix, source_path_for_report(loc.File));
    report.add("%sLine          : %d\n", prefix, loc.Line);
    if (extendedDesc)
    {
        report.add("\n%s\n", desc);
        if (arg1)
        {
            report.add("%s\n", arg1);
            if (arg2)
                report.add("%s\n", arg2);
        }
    }
    else
    {
        report.add("%sDescription   : %s\n", prefix, desc);
        if (arg1)
        {
            if (arg2)
            {
                report.add("%sArgument 0    : %s\n", prefix, arg1);
                report.add("%sArgument 1    : %s\n", prefix, arg2);
            }
            else
                report.add("%sArguments     : %s\n", prefix, arg1);
        }
    }
    report.add("\n");

    Log(assertionInfo);
    FlushLog();

    if (DebuggerIsPresent() || !ShowStack)
        return;

    Log("stack trace:\n");
    report.add("stack trace:\n\n");

    xr_vector<xr_string> stackTrace = BuildStackTrace();
    for (size_t i = 2; i < stackTrace.size(); i++)
    {
        Msg("%s", stackTrace[i].c_str());
        report.add("%s\n", stackTrace[i].c_str());
    }

    FlushLog();
    os_clipboard::copy_to_clipboard(assertionInfo);
}

void xrDebug::Fatal(const ErrorLocation& loc, const char* format, ...)
{
    string1024 desc;
    va_list args;
    va_start(args, format);
    vsnprintf(desc, sizeof(desc), format, args);
    va_end(args);
    bool ignoreAlways = true;
    Fail(ignoreAlways, loc, nullptr, "fatal error", desc);
}

AssertionResult xrDebug::Fail(bool& ignoreAlways, const ErrorLocation& loc, const char* expr, long hresult, const char* arg1,
                   const char* arg2)
{
    return Fail(ignoreAlways, loc, expr, ErrorToString(hresult), arg1, arg2);
}

AssertionResult xrDebug::Fail(bool& ignoreAlways, const ErrorLocation& loc, const char* expr, const char* desc, const char* arg1,
                   const char* arg2)
{
    ScopeLock lock(&failLock);

    if (windowHandler)
        windowHandler->OnErrorDialog(true); // Call it only after locking so that multiple threads won't call this function simultaneously.

    ErrorAfterDialog = true;
    string4096 assertionInfo;
    GatherInfo(assertionInfo, sizeof(assertionInfo) - sizeof(AssertionButtonsHelp), loc, expr, desc, arg1, arg2);

    if (ShowErrorMessage)
        xr_strcat(assertionInfo, AssertionButtonsHelp);

    FlushLog();

    bool resetFullscreen = false;
    AssertionResult result = AssertionResult::abort;
    if (Core.PluginMode)
        /*result =*/ ShowMessage("X-Ray error", assertionInfo); // Do not assign 'result'
    else
    {
        if (ShowErrorMessage)
            result = ShowMessage("Fatal error", assertionInfo, false);

        switch (result)
        {
        case AssertionResult::tryAgain:
            ErrorAfterDialog = false;
            resetFullscreen = !!windowHandler;
            break;

        case AssertionResult::ignore:
            ErrorAfterDialog = false;
            ignoreAlways = true;
            resetFullscreen = !!windowHandler;
            break;

        case AssertionResult::undefined:
            Msg("! The error's window did not open: %s", Platform::error_text(Platform::last_error()).c_str());
            FlushLog();
            [[fallthrough]];
        case AssertionResult::abort:
            [[fallthrough]];
        default:
            if (windowHandler && !DebuggerIsPresent())
                windowHandler->OnFatalError();
            DEBUG_BREAK;
        } // switch (result)
    }

    if (resetFullscreen)
        windowHandler->OnErrorDialog(false); // Call it only before unlocking so that multiple threads won't call this function simultaneously.

    return result;
}

AssertionResult xrDebug::Fail(bool& ignoreAlways, const ErrorLocation& loc, const char* expr, const std::string& desc,
                   const char* arg1, const char* arg2)
{
    return Fail(ignoreAlways, loc, expr, desc.c_str(), arg1, arg2);
}

[[noreturn]]
void xrDebug::DoExit(const std::string& message)
{
    ScopeLock lock(&failLock);

    if (windowHandler)
        windowHandler->OnErrorDialog(true);

    FlushLog();

    if (ShowErrorMessage)
    {
        const auto result = ShowMessage(Core.ApplicationName, message.c_str(), false);
        if (result != AssertionResult::abort && DebuggerIsPresent())
            DEBUG_BREAK;
    }
    else
        ShowMessage(Core.ApplicationName, message.c_str());

    if (windowHandler)
        windowHandler->OnFatalError();

    Platform::end_process(1);
}

namespace
{
struct RendererResult
{
    u32 code;
    pcstr text;
};

// The renderer's own answers (Layers/Vulkan/Core/gvk_types.h), told alike on every system.
constexpr RendererResult RENDERER_RESULTS[] =
{
    { 0x8007000E, "out of memory" },
    { 0x887A0001, "an invalid rendering command" },
    { 0x887A0002, "what was asked for does not exist" },
    { 0x887A0003, "the buffer is too small" },
    { 0x887A0004, "not supported by the graphics driver" },
    { 0x887A0005, "the device was removed" },
    { 0x887A0006, "the GPU stopped responding to commands" },
    { 0x887A0007, "the GPU was reset" },
    { 0x887A000A, "the GPU is still drawing" },
    { 0x887A000B, "the statistics of the frames were interrupted" },
    { 0x887A0020, "an internal graphics driver error" },
};
} // namespace

pcstr xrDebug::ErrorToString(long code)
{
    for (const RendererResult& result : RENDERER_RESULTS)
        if (result.code == u32(code))
            return result.text;

    thread_local std::string text;
    text = Platform::error_text(static_cast<int>(code));
    return text.c_str();
}

void out_of_memory_handler(size_t size)
{
    Memory.release_emergency_reserve();

    xrDebug::OutOfMemoryCallbackFunc cb = xrDebug::GetOutOfMemoryCallback();
    if (cb)
        cb();
    else
    {
        Memory.mem_compact();
        const size_t processHeap = Memory.mem_usage();
        Msg("* [x-ray]: process heap[%zu K]", processHeap / 1024);
        if (g_pStringContainer)
        {
            const auto [ecoStringsBytes, ecoStringsCount] = g_pStringContainer->stat_economy();
            Msg("* [x-ray]: shared string savings[%zu K], count[%zu]", ecoStringsBytes / 1024, ecoStringsCount);
        }
        if (g_pSharedMemoryContainer)
            Msg("* [x-ray]: shared memory savings[%zu K]", g_pSharedMemoryContainer->stat_economy());
        log_vminfo();
    }
    xrDebug::Fatal(DEBUG_INFO, "Out of memory. Memory request: %zu K", size / 1024);
}

void xrDebug::OnFilesystemInitialized()
{
    CrashReporter::OnFilesystemInitialized();
}

bool xrDebug::DebuggerIsPresent()
{
    return Platform::debugger_present();
}

void xrDebug::OnFault(Platform::Fault& fault)
{
    ScopeLock lock(&failLock);

    const int lastError = Platform::last_error();
    if (!ErrorAfterDialog && ShowStack)
    {
        const xr_vector<xr_string> stackTrace = BuildStackTrace(fault, 1024);
        Msg("stack trace:\n");
#ifdef DEBUG
        if (!DebuggerIsPresent())
            os_clipboard::copy_to_clipboard("stack trace:\r\n\r\n");
#endif
        string4096 buffer;
        for (size_t i = 0; i < stackTrace.size(); i++)
        {
            Log(stackTrace[i].c_str());
            xr_sprintf(buffer, sizeof(buffer), "%s\r\n", stackTrace[i].c_str());
#ifdef DEBUG
            if (!DebuggerIsPresent())
                os_clipboard::update_clipboard(buffer);
#endif
        }
        if (lastError)
            Msg("\n[error][%8d]: %s", lastError, Platform::error_text(lastError).c_str());
    }
    FlushLog();
    const bool reportWritten = CrashReporter::WriteCrash(fault);

    if (reportWritten)
        Msg("* Anonymous diagnostic report saved to %s", CrashReporter::LatestReportPath());
    else
        Msg("! Failed to save anonymous diagnostic report");
    FlushLog();

    if (windowHandler)
        windowHandler->OnErrorDialog(true);

    static constexpr pcstr fatalError = "Fatal error";

    AssertionResult msgRes = AssertionResult::abort;

    if (!ErrorAfterDialog && ShowErrorMessage)
    {
        static constexpr pcstr msg = "Fatal error occurred\n\n"
            "Press OK to abort program execution";
        msgRes = ShowMessage(fatalError, msg);
    }

    if (msgRes != AssertionResult::abort)
    {
        constexpr cpcstr debugger = "Please, attach the debugger to the process"
            " if you want to debug this fatal error.";
        ShowMessage("xrDebug", debugger);
        if (DebuggerIsPresent())
            DEBUG_BREAK;
    }

    if (windowHandler)
        windowHandler->OnFatalError();

    if (windowHandler)
        windowHandler->OnErrorDialog(false);
}

static void on_failure(pcstr reason, pcstr expression, pcstr function, pcstr file, int line)
{
    bool ignoreAlways = false;
    if (!expression)
        xrDebug::LogStackTrace(reason);
    xrDebug::Fail(ignoreAlways, {file, line, function}, expression, reason);
}

void xrDebug::OnThreadSpawn()
{
    Platform::prepare_thread();
}

void xrDebug::OnThreadExit()
{
    Platform::leave_thread();
}

void xrDebug::Initialize(pcstr commandLine)
{
    OnThreadSpawn();
    CrashReporter::Initialize();
    SDL_SetAssertionHandler(SDLAssertionHandler, nullptr);
    const Platform::FaultHandlers handlers{OnFault, on_failure, out_of_memory_handler};
    Platform::set_fault_handlers(&handlers);
    ShowErrorMessage = !commandLine || !strstr(commandLine, "-silent_error_mode");
    ShowStack = !commandLine || !strstr(commandLine, "-no_call_stack_assert");
}

void xrDebug::Finalize()
{
    OnThreadExit();
    SDL_SetAssertionHandler(nullptr, nullptr);
    Platform::set_fault_handlers(nullptr);
    ShowErrorMessage = true;
    ShowStack = true;
}
