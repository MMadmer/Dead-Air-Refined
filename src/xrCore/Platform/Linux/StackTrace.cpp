// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Debug/StackTrace.h"

#include "ThreadState.h"

#include <cxxabi.h>
#include <dlfcn.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string_view>

namespace
{
xr_string describe(void* const address)
{
    char text[64];
    Dl_info info{};
    if (!dladdr(address, &info) || !info.dli_fname)
    {
        std::snprintf(text, sizeof(text), "at %p", address);
        return text;
    }
    xr_string said = info.dli_fname;
    // The place in the module, which addr2line takes.
    std::snprintf(text, sizeof(text), " at +0x%zx", static_cast<size_t>(static_cast<char*>(address) - static_cast<char*>(info.dli_fbase)));
    said += text;
    if (info.dli_sname)
    {
        char* const plain = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, nullptr);
        (said += ' ') += plain ? plain : info.dli_sname;
        std::free(plain);
        std::snprintf(text, sizeof(text), " + %zu byte(s)", static_cast<size_t>(static_cast<char*>(address) - static_cast<char*>(info.dli_saddr)));
        said += text;
    }
    return said;
}

xr_vector<xr_string> describe(void* const* frames, const int count, const u16 limit)
{
    xr_vector<xr_string> lines;
    for (int i = 0; i < count && lines.size() < limit; ++i)
        lines.push_back(describe(frames[i]));
    return lines;
}
} // namespace

size_t StackTraceHash()
{
    void* frames[62];
    const int count = backtrace(frames, static_cast<int>(std::size(frames)));
    return std::hash<std::string_view>()({reinterpret_cast<const char*>(frames), count * sizeof(void*)});
}

xr_vector<xr_string> BuildStackTrace(const u16 maxFramesCount)
{
    void* frames[128];
    return describe(frames, backtrace(frames, static_cast<int>(std::size(frames))), maxFramesCount);
}

xr_vector<xr_string> BuildStackTrace(const Platform::Fault& fault, const u16 maxFramesCount)
{
    return BuildStackTrace(fault.thread, maxFramesCount);
}

xr_vector<xr_string> BuildStackTrace(const Platform::ThreadState& thread, const u16 maxFramesCount)
{
    return describe(thread.frames, thread.count, maxFramesCount);
}

xr_vector<AnonymousStackFrame> BuildAnonymousStackTrace(const Platform::ThreadState& thread, const u16 maxFramesCount)
{
    xr_vector<AnonymousStackFrame> result;
    for (int i = 0; i < thread.count && result.size() < maxFramesCount; ++i)
    {
        Dl_info info{};
        if (!dladdr(thread.frames[i], &info) || !info.dli_fname)
            continue;
        const pcstr slash = std::strrchr(info.dli_fname, '/');
        result.push_back({slash ? slash + 1 : info.dli_fname, reinterpret_cast<uintptr_t>(thread.frames[i]) - reinterpret_cast<uintptr_t>(info.dli_fbase)});
    }
    return result;
}
