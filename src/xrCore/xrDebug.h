#pragma once
#include "xrCore/xr_types.h"
#include "xrCommon/xr_string.h"
#include "xrCommon/xr_vector.h"
#include "Threading/Lock.hpp"

#include <string>

struct SDL_Window;

namespace Platform
{
struct Fault;
struct ThreadState;
} // namespace Platform

enum class AssertionResult : int
{
    undefined = -1,
    ignore,
    tryAgain,
    abort,
    ok
};

class ErrorLocation
{
public:
    const char* File = nullptr;
    int Line = -1;
    const char* Function = nullptr;

    ErrorLocation(const char* file, int line, const char* function)
    {
        File = file;
        Line = line;
        Function = function;
    }

    ErrorLocation(const ErrorLocation& rhs) : ErrorLocation(rhs.File, rhs.Line, rhs.Function) { }

    ErrorLocation& operator=(const ErrorLocation& rhs)
    {
        File = rhs.File;
        Line = rhs.Line;
        Function = rhs.Function;
        return *this;
    }
};

class XR_NOVTABLE IWindowHandler
{
public:
    virtual ~IWindowHandler() = 0;
    virtual void* GetApplicationWindowHandle() const = 0;
    virtual SDL_Window* GetApplicationWindow() = 0;
    virtual void OnErrorDialog(bool beforeDialog) = 0;
    virtual void OnFatalError() = 0;
};

inline IWindowHandler::~IWindowHandler() = default;

class XR_NOVTABLE IUserConfigHandler
{
public:
    virtual ~IUserConfigHandler() = 0;
    virtual pcstr GetUserConfigFileName() = 0;
};

inline IUserConfigHandler::~IUserConfigHandler() = default;

class xrDebug
{
public:
    using OutOfMemoryCallbackFunc = void(*)();

private:
    static IWindowHandler* windowHandler;
    static IUserConfigHandler* userConfigHandler;
    static OutOfMemoryCallbackFunc OutOfMemoryCallback;
    static bool ErrorAfterDialog;
    static bool ShowErrorMessage;
    static bool ShowStack;

public:
    xrDebug() = delete;
    static void Initialize(pcstr commandLine);
    static void Finalize();
    static void OnThreadSpawn();
    static void OnThreadExit();
    static void OnFilesystemInitialized();

    static bool DebuggerIsPresent();
    static bool ProcessingFailure() { return failLock.IsLocked(); }

    static IWindowHandler* GetWindowHandler() { return windowHandler; }
    static void SetWindowHandler(IWindowHandler* handler) { windowHandler = handler; }
    static IUserConfigHandler* GetUserConfigHandler() { return userConfigHandler; }
    static void SetUserConfigHandler(IUserConfigHandler* handler) { userConfigHandler = handler; }
    static OutOfMemoryCallbackFunc GetOutOfMemoryCallback() { return OutOfMemoryCallback; }
    static void SetOutOfMemoryCallback(OutOfMemoryCallbackFunc cb) { OutOfMemoryCallback = cb; }
    static bool WouldShowErrorMessage() { return ShowErrorMessage; }
    // What a failed call of the renderer or of the system answered, in words. Good until the thread asks again.
    static pcstr ErrorToString(long code);
    static void GatherInfo(char* assertionInfo, size_t bufferSize, const ErrorLocation& loc, const char* expr,
                           const char* desc, const char* arg1 = nullptr, const char* arg2 = nullptr);
    static void Fatal(const ErrorLocation& loc, const char* format, ...);
    static AssertionResult Fail(bool& ignoreAlways, const ErrorLocation& loc, const char* expr, long hresult,
                     const char* arg1 = nullptr, const char* arg2 = nullptr);
    static AssertionResult Fail(bool& ignoreAlways, const ErrorLocation& loc, const char* expr,
                     const char* desc = "assertion failed", const char* arg1 = nullptr, const char* arg2 = nullptr);
    static AssertionResult Fail(bool& ignoreAlways, const ErrorLocation& loc, const char* expr, const std::string& desc,
                     const char* arg1 = nullptr, const char* arg2 = nullptr);
    [[noreturn]]
    static void DoExit(const std::string& message);

    // Nobody sits before the program (GRIZZLY_UNATTENDED): it says what it has to say and never waits for an answer.
    static bool Unattended();
    static AssertionResult ShowMessage(pcstr title, pcstr message, bool simpleMode = true);

    static void LogStackTrace(const char* header);
    // For what a broken file causes: a mod may bring a thousand of them, and the names of one stack take a tenth of a second.
    // Every stack is told once, and no more than the first 16 of a run.
    static void LogStackTraceOnce(const char* header);
    // Another thread's, from the registers Platform::look_at_thread showed.
    static void LogStackTrace(const char* header, const Platform::ThreadState& thread);

private:
    static Lock failLock;

    static void OnFault(Platform::Fault& fault);
};

// forward declaration
// Definition is in xrCore/_std_extensions.h
inline int xr_sprintf(pstr destination, size_t const buffer_size, pcstr format_string, ...);

// for debug purposes only
template<typename... Args>
std::string make_string(cpcstr format, Args... args)
{
    string4096 log;
    xr_sprintf(log, std::size(log), format, std::forward<Args>(args)...);
    return log;
}

#include "xrDebug_macros.h"
