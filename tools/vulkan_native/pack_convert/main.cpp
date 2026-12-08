// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// pack_convert --in <folder> [--out <folder>] [--check-only] [--jobs <n>] [--dxc <folder>] [--list]
// pack_convert --prove-compile <shader root> [--dxc <folder>]
// pack_convert --prove-all <shader root> [--dxc <folder>]
//
// Reads every cache file of the present Vulkan pack under --in (DXL1 around a first container), gives its SPIR-V the
// bindings the layer gave it at run time, reflects the SPIR-V with xrVulkanShader and compares the result with the
// reflection of the DXIL twin. Without --check-only it writes each shader to the same relative path under --out as a
// cache file around container v2 (the source crc kept, no reflection blob). Nothing is compiled.
// --dxc names the folder of dxcompiler.dll (the executable's folder by default); --list prints every difference
// instead of three of each class. The exit code is 0 when no difference is unexplained and nothing failed.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "pack_convert.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace fs = std::filesystem;
using namespace pack_convert;

namespace
{
struct Options
{
    fs::path in, out, prove;
    std::wstring dxc;
    bool checkOnly = false;
    bool list = false;
    bool proveAll = false;
    unsigned jobs = 0;
};

struct Totals
{
    std::mutex lock;
    size_t shaders = 0, differing = 0, unexplained = 0, failed = 0, written = 0, skipped = 0;
    std::map<std::string, size_t> stages;
    std::map<std::string, size_t> kinds;
    std::set<std::string> explainedKinds;
    std::map<std::string, std::vector<std::string>> examples;
    std::vector<std::string> failures;
};

bool ReadFile(const fs::path& path, std::vector<uint8_t>& out)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return false;
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    file.seekg(0, std::ios::beg);
    out.resize(size_t(size));
    return size == 0 || bool(file.read(reinterpret_cast<char*>(out.data()), size));
}

bool WriteFile(const fs::path& path, const std::vector<uint8_t>& bytes)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    return file && file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

void Process(const Options& o, const fs::path& path, TwinReflector& twin, Totals& totals)
{
    const std::string name = fs::relative(path, o.in).generic_string();
    std::vector<uint8_t> bytes;
    CacheFile cache;
    LegacyContainer legacy;
    std::string error;
    if (!ReadFile(path, bytes) || !ReadCacheFile(bytes, cache, error) || !ReadLegacyContainer(cache.object, legacy, error))
    {
        std::lock_guard lock(totals.lock);
        ++totals.skipped;
        return;
    }
    std::vector<std::string> unbound;
    gvk::shader::Reflection spirv, dxil;
    std::vector<Difference> differences;
    bool ok = Renumber(legacy.spirv, legacy.table, unbound, error) &&
        gvk::shader::Reflect(legacy.spirv.data(), legacy.spirv.size(), spirv, error);
    if (ok)
        ok = twin.Reflect(cache.reflection.empty() ? legacy.dxil : cache.reflection, spirv.stage, dxil, error);
    if (ok)
        Compare(spirv, dxil, differences, &twin.Unread());
    for (const uint32_t capability : spirv.capabilities)
    {
        if (gvk::shader::AbilityOf(capability) == gvk::shader::AbilityUnknown)
            differences.push_back({"capability the library does not name", "Capability " + std::to_string(capability)});
    }
    std::vector<uint8_t> written;
    if (ok && !o.checkOnly)
    {
        std::vector<uint8_t> container;
        gvk::shader::WriteContainer(spirv, legacy.spirv.data(), legacy.spirv.size(), container);
        gvk::shader::ContainerView view;
        if (!gvk::shader::ReadContainer(container.data(), container.size(), view, error) ||
            !SameReflection(view.reflection, spirv) || view.spirvWords != legacy.spirv.size())
        {
            ok = false;
            if (error.empty())
                error = "the container does not read back as written";
        }
        else
            WriteCacheFile(cache.sourceCrc, container, written);
    }
    if (ok && !o.checkOnly && !WriteFile(o.out / fs::relative(path, o.in), written))
    {
        ok = false;
        error = "cannot write the converted file";
    }

    std::lock_guard lock(totals.lock);
    ++totals.shaders;
    if (!ok)
    {
        ++totals.failed;
        totals.failures.push_back(name + ": " + error);
        return;
    }
    ++totals.stages[StageName(spirv.stage)];
    if (!o.checkOnly)
        ++totals.written;
    if (differences.empty())
        return;
    ++totals.differing;
    if (std::any_of(differences.begin(), differences.end(), [](const Difference& d) { return !d.explained; }))
        ++totals.unexplained;
    for (const Difference& d : differences)
    {
        ++totals.kinds[d.kind];
        if (d.explained)
            totals.explainedKinds.insert(d.kind);
        std::vector<std::string>& examples = totals.examples[d.kind];
        if (o.list || examples.size() < 3)
            examples.push_back(name + ": " + d.detail);
    }
}

bool ParseOptions(int argc, char** argv, Options& o)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        const bool hasValue = i + 1 < argc;
        if (arg == "--in" && hasValue)
            o.in = Utf8Path(argv[++i]);
        else if (arg == "--out" && hasValue)
            o.out = Utf8Path(argv[++i]);
        else if (arg == "--dxc" && hasValue)
            o.dxc = Utf8Path(argv[++i]).wstring();
        else if (arg == "--jobs" && hasValue)
            o.jobs = unsigned(std::strtoul(argv[++i], nullptr, 10));
        else if (arg == "--prove-compile" && hasValue)
            o.prove = Utf8Path(argv[++i]);
        else if (arg == "--check-only")
            o.checkOnly = true;
        else if (arg == "--prove-all" && hasValue)
        {
            o.prove = Utf8Path(argv[++i]);
            o.proveAll = true;
        }
        else if (arg == "--list")
            o.list = true;
        else
        {
            std::fprintf(stderr, "unknown argument: %s\n", arg.c_str());
            return false;
        }
    }
    if (!o.prove.empty())
        return true;
    if (o.in.empty() || (!o.checkOnly && o.out.empty()))
    {
        std::fprintf(stderr, "usage: pack_convert --in <folder> (--out <folder> | --check-only) [--jobs <n>] "
                             "[--dxc <folder>] [--list]\n"
                             "       pack_convert (--prove-compile | --prove-all) <shader root> [--dxc <folder>]\n");
        return false;
    }
    return true;
}
} // namespace

int main(int argc, char** argv)
{
    Options o;
    if (!ParseOptions(argc, argv, o))
        return 2;
    if (o.dxc.empty())
    {
        wchar_t exe[MAX_PATH]{};
        o.dxc = fs::path(std::wstring(exe, GetModuleFileNameW(nullptr, exe, MAX_PATH))).parent_path().wstring();
    }
    std::string reason;
    if (!LoadDxc(o.dxc, reason))
    {
        std::fprintf(stderr, "%s\n", reason.c_str());
        return 2;
    }
    std::printf("dxcompiler %s\n", gvk::shader::CompilerVersion());
    if (!o.prove.empty())
        return ProveCompile(o.prove.string(), o.proveAll) ? 1 : 0;

    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(o.in, ec), end; !ec && it != end; it.increment(ec))
    {
        if (it->is_regular_file())
            files.push_back(it->path());
    }
    if (ec)
    {
        std::fprintf(stderr, "cannot list %s\n", o.in.string().c_str());
        return 2;
    }
    std::sort(files.begin(), files.end());

    Totals totals;
    std::atomic<size_t> next{0};
    const unsigned jobs = (std::max)(1u, o.jobs ? o.jobs : std::thread::hardware_concurrency());
    std::vector<std::thread> workers;
    for (unsigned j = 0; j < jobs; ++j)
    {
        workers.emplace_back([&] {
            TwinReflector twin;
            for (size_t i; (i = next++) < files.size();)
                Process(o, files[i], twin, totals);
        });
    }
    for (std::thread& t : workers)
        t.join();

    std::printf("shaders: %zu (", totals.shaders);
    bool first = true;
    for (const auto& [stage, count] : totals.stages)
    {
        std::printf("%s%s %zu", first ? "" : ", ", stage.c_str(), count);
        first = false;
    }
    std::printf("), other files: %zu\n", totals.skipped);
    std::printf("shaders with differences: %zu (unexplained: %zu), failed: %zu%s\n", totals.differing,
        totals.unexplained, totals.failed,
        o.checkOnly ? "" : (", written: " + std::to_string(totals.written)).c_str());
    for (const auto& [kind, count] : totals.kinds)
    {
        std::printf("  %-52s %6zu  %s\n", kind.c_str(), count,
            totals.explainedKinds.count(kind) ? "explained" : "UNEXPLAINED");
        for (const std::string& example : totals.examples[kind])
            std::printf("      %s\n", example.c_str());
    }
    std::sort(totals.failures.begin(), totals.failures.end());
    for (const std::string& failure : totals.failures)
        std::printf("  failed: %s\n", failure.c_str());
    return totals.unexplained || totals.failed ? 1 : 0;
}
