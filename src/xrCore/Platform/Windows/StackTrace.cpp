#include "stdafx.h"

#include "xrCore/Debug/StackTrace.h"

#include "ThreadState.h"
#include "xrCore/Threading/ScopeLock.hpp"

#include <DbgHelp.h>

namespace
{
constexpr DWORD MACHINE_TYPE = IMAGE_FILE_MACHINE_AMD64;

Lock s_dbghelp_lock;

HMODULE s_dbghelp{};

decltype(&SymInitialize)          symInitialize{};
decltype(&SymCleanup)             symCleanup{};
decltype(&SymGetOptions)          symGetOptions{};
decltype(&SymSetOptions)          symSetOptions{};
decltype(&StackWalk)              stackWalk{};
decltype(&SymFunctionTableAccess) symFunctionTableAccess{};
decltype(&SymGetModuleBase)       symGetModuleBase{};
decltype(&SymGetSymFromAddr)      symGetSymFromAddr{};
decltype(&SymGetLineFromAddr)     symGetLineFromAddr{};

template <typename T>
ICF void load_function(T& func, cpcstr name)
{
    func = reinterpret_cast<T>(GetProcAddress(s_dbghelp, name)); // NOLINT(clang-diagnostic-cast-function-type-strict)

    if (!func)
        Msg("! [StackTraceBuilder] Failed to load %s function", name);
}

#define STRINGIZE_HELPER(value) #value
#define STRINGIZE(value) STRINGIZE_HELPER(value)

ICF void init_dbghelp()
{
    s_dbghelp = GetModuleHandleA("dbghelp.dll");
    if (!s_dbghelp)
        s_dbghelp = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

    if (!s_dbghelp)
    {
        Log("! [StackTraceBuilder] Failed to load dbghelp.dll");
        return;
    }

    load_function(symGetOptions, "SymGetOptions");
    load_function(symSetOptions, "SymSetOptions");
    load_function(symInitialize, "SymInitialize");
    load_function(symCleanup,    "SymCleanup");

    load_function(stackWalk, STRINGIZE(StackWalk));
    load_function(symGetModuleBase, STRINGIZE(SymGetModuleBase));
    load_function(symGetSymFromAddr, STRINGIZE(SymGetSymFromAddr));
    load_function(symGetLineFromAddr, STRINGIZE(SymGetLineFromAddr));
    load_function(symFunctionTableAccess, STRINGIZE(SymFunctionTableAccess));
}

#undef STRINGIZE_HELPER
#undef STRINGIZE
} // namespace

struct StackTraceBuilder
{
    StackTraceBuilder();
    ~StackTraceBuilder();

    bool GetNextStackFrameAddress(LPSTACKFRAME stackFrame, PCONTEXT threadCtx, DWORD64& address);
    bool GetNextStackFrameString(LPSTACKFRAME stackFrame, PCONTEXT threadCtx, xr_string& frameStr);

    bool IsInitialized{};
    bool OwnsSymbolSession{};
};

StackTraceBuilder::StackTraceBuilder()
{
    if (!s_dbghelp)
        init_dbghelp();

    if (!s_dbghelp)
        return;

    u32 dwOptions = symGetOptions();
    symSetOptions(dwOptions | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);

    IsInitialized = symInitialize(GetCurrentProcess(), nullptr, TRUE);
    OwnsSymbolSession = IsInitialized;

    if (!IsInitialized)
    {
        const DWORD error = GetLastError();
        if (error == ERROR_INVALID_PARAMETER)
            IsInitialized = true;
        else
            Msg("[StackTraceBuilder] SymInitialize failed with error: 0x%u", error);
    }
}

StackTraceBuilder::~StackTraceBuilder()
{
    if (OwnsSymbolSession)
        symCleanup(GetCurrentProcess());
}

bool StackTraceBuilder::GetNextStackFrameString(LPSTACKFRAME stackFrame, PCONTEXT threadCtx, xr_string& frameStr)
{
    DWORD64 address = 0;
    if (!GetNextStackFrameAddress(stackFrame, threadCtx, address))
        return false;

    frameStr.clear();
    string512 formatBuff;

    ///
    /// Module name
    ///
    HINSTANCE hModule = (HINSTANCE)symGetModuleBase(GetCurrentProcess(), address);
    if (hModule && GetModuleFileName(hModule, formatBuff, _countof(formatBuff)))
    {
        frameStr.append(formatBuff);
    }

    ///
    /// Address
    ///
    xr_sprintf(formatBuff, _countof(formatBuff), " at %p", address);
    frameStr.append(formatBuff);

    ///
    /// Function info
    ///
    u8 arrSymBuffer[512]{};
    PIMAGEHLP_SYMBOL functionInfo = reinterpret_cast<PIMAGEHLP_SYMBOL>(arrSymBuffer);
    functionInfo->SizeOfStruct  = sizeof(*functionInfo);
    functionInfo->MaxNameLength = sizeof(arrSymBuffer) - sizeof(*functionInfo) + 1;
    DWORD_PTR dwFunctionOffset;

    BOOL result = symGetSymFromAddr(GetCurrentProcess(), address, &dwFunctionOffset, functionInfo);

    if (result)
    {
        if (dwFunctionOffset)
        {
            xr_sprintf(formatBuff, _countof(formatBuff), " %s() + %llu byte(s)", functionInfo->Name, dwFunctionOffset);
        }
        else
        {
            xr_sprintf(formatBuff, _countof(formatBuff), " %s()", functionInfo->Name);
        }
        frameStr.append(formatBuff);
    }

    ///
    /// Source info
    ///
    DWORD dwLineOffset;
    IMAGEHLP_LINE sourceInfo = {};
    sourceInfo.SizeOfStruct = sizeof(sourceInfo);

    result = symGetLineFromAddr(GetCurrentProcess(), address, &dwLineOffset, &sourceInfo);

    if (result)
    {
        if (dwLineOffset)
        {
            xr_sprintf(formatBuff, _countof(formatBuff), " in %s line %u + %u byte(s)", sourceInfo.FileName,
                sourceInfo.LineNumber, dwLineOffset);
        }
        else
        {
            xr_sprintf(formatBuff, _countof(formatBuff), " in %s line %u", sourceInfo.FileName, sourceInfo.LineNumber);
        }
        frameStr.append(formatBuff);
    }

    return true;
}

bool StackTraceBuilder::GetNextStackFrameAddress(LPSTACKFRAME stackFrame, PCONTEXT threadCtx, DWORD64& address)
{
    const BOOL result = stackWalk(MACHINE_TYPE, GetCurrentProcess(), GetCurrentThread(), stackFrame, threadCtx, nullptr,
        symFunctionTableAccess, symGetModuleBase, nullptr);
    if (result == FALSE || stackFrame->AddrPC.Offset == 0)
        return false;

    address = stackFrame->AddrPC.Offset;
    return true;
}

STACKFRAME MakeInitialStackFrame(PCONTEXT threadCtx)
{
    STACKFRAME stackFrame{};
    stackFrame.AddrPC.Mode = AddrModeFlat;
    stackFrame.AddrStack.Mode = AddrModeFlat;
    stackFrame.AddrFrame.Mode = AddrModeFlat;
    stackFrame.AddrBStore.Mode = AddrModeFlat;

    stackFrame.AddrPC.Offset = threadCtx->Rip;
    stackFrame.AddrStack.Offset = threadCtx->Rsp;
    stackFrame.AddrFrame.Offset = threadCtx->Rbp;

    return stackFrame;
}

xr_vector<xr_string> BuildStackTrace(const Platform::ThreadState& thread, u16 maxFramesCount)
{
    // (The walk changes the registers it is given.)
    CONTEXT registers = Platform::context_of(thread);
    PCONTEXT threadCtx = &registers;
    ScopeLock Lock(&s_dbghelp_lock);

    StackTraceBuilder builder;
    if (!builder.IsInitialized)
        return {};

    xr_vector<xr_string> traceResult;
    xr_string frameStr;

    traceResult.reserve(maxFramesCount);

    STACKFRAME stackFrame = MakeInitialStackFrame(threadCtx);

    while (builder.GetNextStackFrameString(&stackFrame, threadCtx, frameStr) && traceResult.size() < maxFramesCount)
    {
        traceResult.emplace_back(std::move(frameStr));
    }

    return traceResult;
}

xr_vector<xr_string> BuildStackTrace(const Platform::Fault& fault, u16 maxFramesCount)
{
    return BuildStackTrace(Platform::state_of(*Platform::exception_of(fault).ContextRecord), maxFramesCount);
}

xr_vector<AnonymousStackFrame> BuildAnonymousStackTrace(const Platform::ThreadState& thread, u16 maxFramesCount)
{
    CONTEXT registers = Platform::context_of(thread);
    PCONTEXT threadCtx = &registers;
    ScopeLock lock(&s_dbghelp_lock);

    StackTraceBuilder builder;
    if (!builder.IsInitialized)
        return {};

    xr_vector<AnonymousStackFrame> result;
    result.reserve(maxFramesCount);

    STACKFRAME stackFrame = MakeInitialStackFrame(threadCtx);
    DWORD64 address = 0;
    while (builder.GetNextStackFrameAddress(&stackFrame, threadCtx, address) && result.size() < maxFramesCount)
    {
        const DWORD64 moduleBase = symGetModuleBase(GetCurrentProcess(), address);
        if (!moduleBase)
            continue;

        string_path modulePath{};
        if (!GetModuleFileNameA(reinterpret_cast<HMODULE>(moduleBase), modulePath, std::size(modulePath)))
            continue;

        pcstr moduleName = modulePath;
        if (pcstr slash = strrchr(modulePath, '\\'))
            moduleName = slash + 1;
        if (pcstr slash = strrchr(moduleName, '/'))
            moduleName = slash + 1;

        result.push_back({moduleName, static_cast<uintptr_t>(address - moduleBase)});
    }

    return result;
}

size_t StackTraceHash()
{
    void* frames[62];
    ULONG hash = 0;
    RtlCaptureStackBackTrace(1, ULONG(std::size(frames)), frames, &hash);
    return hash;
}

xr_vector<xr_string> BuildStackTrace(u16 maxFramesCount)
{
    CONTEXT currentThreadCtx = {};

    RtlCaptureContext(&currentThreadCtx); /// GetThreadContext can't be used on the current thread
    currentThreadCtx.ContextFlags = CONTEXT_FULL;

    return BuildStackTrace(Platform::state_of(currentThreadCtx), maxFramesCount);
}
