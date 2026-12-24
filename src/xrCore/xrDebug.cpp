#include "stdafx.h"
#pragma hdrstop

#include "xrDebug.h"
#include "Debug/CrashReport.h"
#include "Debug/StackTrace.h"
#include "os_clipboard.h"
#include "log.h"
#include "Threading/ScopeLock.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <stacktrace>

#   include <dbghelp.h>
#   include <direct.h>
#   include <new.h> // for _set_new_mode

constexpr SDL_MessageBoxButtonData buttons[] =
{
    /* .flags, .buttonID, .text */
    { 0, (int)AssertionResult::ignore, "Continue"  },
    { 0, (int)AssertionResult::tryAgain, "Try again" },

    { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT |
      SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT,
         (int)AssertionResult::abort, "Cancel" }
};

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

    HWND hwnd = nullptr;
    if (windowHandler)
        hwnd = static_cast<HWND>(windowHandler->GetApplicationWindowHandle());
    // A box owned by a window of another thread disables it, which waits for that thread: from a thread that failed
    // while the window's thread waits for it, the box has no owner and stays on top.
    UINT topmost = 0;
    if (hwnd && GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId())
    {
        hwnd = nullptr;
        topmost = MB_TOPMOST | MB_SETFOREGROUND;
    }

    if (simpleMode)
    {
        MessageBox(hwnd, message, title, MB_OK | MB_ICONERROR | MB_SYSTEMMODAL | topmost);
        return AssertionResult::ok;
    }

    const int result = MessageBox(hwnd, message, title,
        MB_CANCELTRYCONTINUE | MB_ICONERROR | MB_SYSTEMMODAL | topmost);

    switch (result)
    {
    case IDCANCEL: return AssertionResult::abort;
    case IDTRYAGAIN: return AssertionResult::tryAgain;
    case IDCONTINUE: return AssertionResult::ignore;
    default: return AssertionResult::undefined;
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
xrDebug::UnhandledExceptionFilter xrDebug::PrevFilter = nullptr;
xrDebug::OutOfMemoryCallbackFunc xrDebug::OutOfMemoryCallback = nullptr;
bool xrDebug::ErrorAfterDialog = false;
bool xrDebug::ShowErrorMessage = true;

Lock xrDebug::failLock;

void xrDebug::LogStackTraceOnce(const char* header)
{
    constexpr size_t most = 16;
    static Lock lock;
    static xr_set<size_t> told;
    const size_t place = std::hash<std::stacktrace>()(std::stacktrace::current());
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

void xrDebug::LogStackTrace(const char* header, PCONTEXT threadContext)
{
    xr_vector<xr_string> stackTrace = BuildStackTrace(threadContext, 128);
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

    if (DebuggerIsPresent() || strstr(GetCommandLine(), "-no_call_stack_assert"))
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
    return Fail(ignoreAlways, loc, expr, xrDebug::ErrorToString(hresult), arg1, arg2);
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
            Msg("! The error's window did not open: %s", ErrorToString(GetLastError()));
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

    TerminateProcess(GetCurrentProcess(), 1);
    // if you're under debugger, you can jump here manually
    if (windowHandler)
        windowHandler->OnErrorDialog(false);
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

    thread_local string1024 text;
    DWORD length = FormatMessage(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, text,
        sizeof(text), nullptr);
    while (length && isspace(u8(text[length - 1])))
        text[--length] = 0;
    if (!length)
        xr_sprintf(text, "error 0x%08X", u32(code));
    return text;
}

int out_of_memory_handler(size_t size)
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
    return 1;
}

void xrDebug::SetupExceptionHandler()
{
    const auto prevMode = SetErrorMode(SEM_NOGPFAULTERRORBOX);
    SetErrorMode(prevMode | SEM_NOGPFAULTERRORBOX);
    CrashReporter::Initialize();
}

void xrDebug::OnFilesystemInitialized()
{
    CrashReporter::OnFilesystemInitialized();
}

bool xrDebug::DebuggerIsPresent()
{
    return IsDebuggerPresent();
}

void xrDebug::FormatLastError(char* buffer, const size_t& bufferSize)
{
    const int lastErr = GetLastError();
    if (lastErr == ERROR_SUCCESS)
    {
        *buffer = 0;
        return;
    }
    void* msg = nullptr;
    FormatMessage(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM, nullptr, lastErr,
                  MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (pstr)&msg, 0, nullptr);
    // XXX nitrocaster: check buffer overflow
    xr_sprintf(buffer, bufferSize, "[error][%8d]: %s", lastErr, (char*)msg);
    LocalFree(msg);
}

LONG WINAPI xrDebug::UnhandledFilter(EXCEPTION_POINTERS* exPtrs)
{
    ScopeLock lock(&failLock);

    string256 errMsg;
    FormatLastError(errMsg, sizeof(errMsg));
    if (!ErrorAfterDialog && !strstr(GetCommandLine(), "-no_call_stack_assert"))
    {
        CONTEXT save = *exPtrs->ContextRecord;
        xr_vector<xr_string> stackTrace = BuildStackTrace(exPtrs->ContextRecord, 1024);
        *exPtrs->ContextRecord = save;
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
        if (*errMsg)
        {
            Msg("\n%s", errMsg);
            xr_strcat(errMsg, "\r\n");
#ifdef DEBUG
            if (!DebuggerIsPresent())
                os_clipboard::update_clipboard(buffer);
#endif
        }
    }
    FlushLog();
    const bool reportWritten = CrashReporter::WriteCrash(exPtrs);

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

    return EXCEPTION_EXECUTE_HANDLER;
}

[[noreturn]]
void xr_terminate()
{
    RaiseException(EXCEPTION_NONCONTINUABLE_EXCEPTION, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    TerminateProcess(GetCurrentProcess(), EXCEPTION_NONCONTINUABLE_EXCEPTION);
}

static void handler_base(const char* reason)
{
    xrDebug::LogStackTrace(reason);
    bool ignoreAlways = false;
    xrDebug::Fail(ignoreAlways, DEBUG_INFO, nullptr, reason, nullptr, nullptr);
}

static void invalid_parameter_handler(const wchar_t* expression, const wchar_t* function, const wchar_t* file,
                                      unsigned int line, uintptr_t reserved)
{
    bool ignoreAlways = false;
    string4096 mbExpression;
    string4096 mbFunction;
    string4096 mbFile;
    size_t convertedChars = 0;
    if (expression)
        wcstombs_s(&convertedChars, mbExpression, sizeof(mbExpression), expression, (wcslen(expression) + 1) * 2);
    else
        xr_strcpy(mbExpression, "");
    if (function)
        wcstombs_s(&convertedChars, mbFunction, sizeof(mbFunction), function, (wcslen(function) + 1) * 2);
    else
        xr_strcpy(mbFunction, __FUNCTION__);
    if (file)
        wcstombs_s(&convertedChars, mbFile, sizeof(mbFile), file, (wcslen(file) + 1) * 2);
    else
    {
        line = __LINE__;
        xr_strcpy(mbFile, __FILE__);
    }
    xrDebug::Fail(ignoreAlways, {mbFile, int(line), mbFunction}, mbExpression, "invalid parameter");
}

void xrDebug::OnThreadSpawn()
{
    // What a thread that ran out of its stack has left to write its report on.
    ULONG reportStack = 128 * 1024;
    SetThreadStackGuarantee(&reportStack);

#ifndef __SANITIZE_ADDRESS__
    std::signal(SIGINT,  nullptr);
    std::signal(SIGILL,  +[](int signal) { handler_base("illegal instruction"); });
    std::signal(SIGFPE,  +[](int signal) { handler_base("floating point error"); });
#   ifdef DEBUG
    std::signal(SIGSEGV, +[](int signal) { handler_base("segmentation fault"); });
#   endif
    std::signal(SIGABRT, +[](int signal) { handler_base("application is aborting"); });
    std::signal(SIGTERM, +[](int signal) { handler_base("termination with exit code 3"); });

    std::signal(SIGABRT_COMPAT, +[](int signal) { handler_base("application is aborting"); });
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _set_invalid_parameter_handler(&invalid_parameter_handler);
    _set_new_mode(1);
    _set_new_handler(&out_of_memory_handler);
    _set_purecall_handler(+[] { handler_base("pure virtual function call"); });

    std::set_terminate(xr_terminate);
#endif
}

void xrDebug::OnThreadExit()
{
#ifndef __SANITIZE_ADDRESS__
    std::signal(SIGINT,  nullptr);
    std::signal(SIGILL,  nullptr);
    std::signal(SIGFPE,  nullptr);
    std::signal(SIGSEGV, nullptr);
    std::signal(SIGABRT, nullptr);
    std::signal(SIGTERM, nullptr);
    std::set_terminate(nullptr);

    std::signal(SIGABRT_COMPAT, nullptr);
    _set_abort_behavior(0, 0);
    _set_invalid_parameter_handler(nullptr);
    _set_new_mode(1);
    _set_new_handler(nullptr);
    _set_purecall_handler(nullptr);
#endif
}

void xrDebug::Initialize(pcstr commandLine)
{
    OnThreadSpawn();
    SetupExceptionHandler();
    SDL_SetAssertionHandler(SDLAssertionHandler, nullptr);
    // exception handler to all "unhandled" exceptions
    PrevFilter = SetUnhandledExceptionFilter(UnhandledFilter);
    ShowErrorMessage = !commandLine || !strstr(commandLine, "-silent_error_mode");
}

void xrDebug::Finalize()
{
    OnThreadExit();
    SDL_SetAssertionHandler(nullptr, nullptr);
    SetUnhandledExceptionFilter(PrevFilter);
    PrevFilter = nullptr;
    ShowErrorMessage = true;
}
