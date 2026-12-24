// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// GrizzlyFuzz and GrizzlyFuzzGame: libFuzzer over one target.
//
//     GrizzlyFuzz --list
//     GrizzlyFuzz --seeds=<folder> --target=<name>       writes the target's seeds there
//     GrizzlyFuzz --target=<name> [--log] [the options of libFuzzer] <corpus folder> | <file> ...
//
// --log prints what the engine writes into its log.
#include "fuzz.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>

#include <windows.h>
#include <DbgHelp.h>

namespace
{
const fuzz::Target* g_target;

int write_seeds(const std::filesystem::path& folder)
{
    fuzz::Seeds seeds;
    g_target->seed(seeds);
    std::filesystem::create_directories(folder);
    for (size_t i = 0; i < seeds.files.size(); ++i)
    {
        const std::vector<u8>& file = seeds.files[i];
        std::ofstream(folder / std::format("seed-{}", i), std::ios::binary).write(reinterpret_cast<const char*>(file.data()), file.size());
    }
    return 0;
}
} // namespace

extern "C" int LLVMFuzzerInitialize(int* argc, char*** argv)
{
    std::string_view seeds;
    for (int i = 1; i < *argc; ++i)
    {
        const std::string_view argument = (*argv)[i];
        if (argument == "--list")
        {
            for (const fuzz::Target* target = fuzz::first(); target; target = target->next)
                std::printf("%s\n", target->name);
            std::exit(0);
        }
        if (argument.starts_with("--target="))
            g_target = fuzz::find(argument.substr(9));
        if (argument.starts_with("--seeds="))
            seeds = argument.substr(8);
        if (argument == "--log")
            SetLogCB(LogCallback([](void*, const char* line) { std::fprintf(stderr, "    %s\n", line); }, nullptr));
    }
    if (!g_target)
    {
        std::printf("no such target: --target=<name>, one of --list\n");
        std::exit(2);
    }

    // The symbols stay loaded: the engine opens them for every call stack it tells, a third of a second each.
    SymInitialize(GetCurrentProcess(), nullptr, TRUE);
    // A text too long for its buffer ends the process past every handler unless the runtime is told of one.
    _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t) { std::abort(); });
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _putenv_s("GRIZZLY_UNATTENDED", "1");
    Core.Initialize("GrizzlyFuzz", "", false);
    // The first call stack reads the program's database for seconds, which are not the first broken input's.
    xrDebug::LogStackTrace("The search begins");
    if (!seeds.empty())
    {
        const int code = write_seeds(seeds);
        std::fflush(nullptr);
        std::_Exit(code);
    }
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const u8* data, size_t size)
{
    fuzz::run(*g_target, {data, size});
    return 0;
}
