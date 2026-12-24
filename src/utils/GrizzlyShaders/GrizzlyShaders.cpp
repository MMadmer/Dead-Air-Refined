// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The release's compiled shaders. A release-time tool, never shipped to a player.
//
//   GrizzlyShaders pack <out folder> <r3 folder>...
//       Compiles every permutation the list of the options declares (gvk_shader_options.inl) into <out>/shaders.index and
//       <out>/modules. The shader folders lie over each other, a later one over the earlier.
//   GrizzlyShaders check <pack folder> <r3 folder>...
//       Whether a pack was made of these shaders by this compiler: every declared permutation is in it. Compiles nothing.
//   GrizzlyShaders list <r3 folder>...
//       A line for every declared permutation: the shader's path and what the compiler is run with, set apart by tabs.
//       Compiles nothing.
//
// A shader that does not compile is named and goes into the index as such: the shaders of the original game hold some that no
// pass draws with. One set of shaders gives the same pack on every machine.
//
// Exits with 1 on a failure and for a pack that is not of these shaders, with 2 without the arguments it needs.

#include "gvk_shader_display.h"
#include "gvk_shader_options.h"

#include "xrCore/Platform/WideText.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
namespace fs = std::filesystem;
using namespace gvk::shader;

bool ReadFile(const fs::path& path, std::string& text)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return false;
    text.assign(std::istreambuf_iterator<char>(file), {});
    return !file.bad();
}

void WriteFile(const fs::path& path, const std::vector<uint8_t>& bytes)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    file.close();
    if (!file)
        throw std::runtime_error("cannot write " + path.string());
}

// The shader folder the game sees: the renderer's folders over each other, behind them the folder each lies in.
class Tree
{
public:
    explicit Tree(const std::vector<fs::path>& folders)
    {
        for (const fs::path& folder : folders)
        {
            if (!fs::is_directory(folder))
                throw std::runtime_error("no such folder: " + folder.string());
            for (const fs::directory_entry& entry : fs::recursive_directory_iterator(folder))
            {
                if (!entry.is_regular_file())
                    continue;
                const std::u8string name = entry.path().lexically_relative(folder).generic_u8string();
                files[SourcePath({reinterpret_cast<const char*>(name.data()), name.size()})] = entry.path();
            }
            m_roots.insert(m_roots.begin(), fs::absolute(folder).lexically_normal().parent_path());
        }
    }

    bool read(const std::string& path, std::string& text) const
    {
        if (const auto found = files.find(path); found != files.end())
            return ReadFile(found->second, text);
        return std::ranges::any_of(m_roots, [&](const fs::path& root) { return ReadFile(root / path, text); });
    }

    std::map<std::string, fs::path> files;

private:
    std::vector<fs::path> m_roots;
};

struct Job
{
    Permutation permutation;
    Session session;
    uint64_t key = 0;
};

// Every declared permutation of the tree once, in the order of the files. The jobs look into `texts`.
std::vector<Job> Declare(const Tree& tree, Sources& sources, std::map<std::string, std::string>& texts)
{
    static constexpr std::string_view kStages[] = {"vs", "ps", "gs", "hs", "ds", "cs"};
    std::vector<Job> jobs;
    std::set<uint64_t> keys;
    for (const auto& [path, file] : tree.files)
    {
        const std::string extension = path.substr(path.find_last_of('.') + 1);
        const bool native = extension == "hlsl";
        if (!native && std::ranges::find(kStages, extension) == std::end(kStages))
            continue;
        std::string& text = texts[path];
        if (!ReadFile(file, text))
            throw std::runtime_error("cannot read " + path);
        // As the renderer compiles it: a shader that writes a display's colour with the way into the linear scene.
        if (extension == "ps")
        {
            if (SceneShader taken = TakeIntoScene(path, text, sources); !taken.source.empty())
                text = std::move(taken.source);
        }
        // The other .hlsl files are parts of the passes.
        if (native && !ScanSource(text).names("numthreads"))
            continue;
        for (DeclaredPermutation& declared : DeclaredPermutations(sources, path, text, native))
        {
            Job job;
            job.permutation.path = path;
            job.permutation.source = text;
            job.permutation.native = native;
            job.permutation.entry = native ? "main" : EntryPoint(extension[0], text);
            job.permutation.target = native ? "cs_6_5" : extension + "_5_0";
            job.permutation.defines = std::move(declared.defines);
            job.session.waveLanes = declared.waveLanes;
            job.key = KeyOf(job.session, sources, job.permutation).whole();
            if (keys.insert(job.key).second)
                jobs.push_back(std::move(job));
        }
    }
    return jobs;
}

int List(const std::vector<Job>& jobs, Sources& sources)
{
    for (const Job& job : jobs)
    {
        std::string line = job.permutation.path;
        for (const std::wstring& argument : PermutationCommand(job.session, sources, job.permutation))
            line += '\t' + Platform::Narrow(argument);
        std::puts(line.c_str());
    }
    return 0;
}

std::string FirstError(const std::string& messages)
{
    const size_t error = messages.find("error:");
    const size_t start = error == std::string::npos ? 0 : messages.find_last_of('\n', error) + 1;
    return messages.substr(start, messages.find('\n', start) - start);
}

int Pack(const fs::path& out, const std::vector<Job>& jobs, Sources& sources)
{
    const fs::path indexPath = out / "shaders.index";
    fs::remove(indexPath);
    fs::remove_all(out / "modules");
    fs::create_directories(out / "modules");

    std::mutex lock;
    std::vector<PackEntry> entries;
    std::set<uint64_t> modules;
    std::map<std::string, std::string> refused; // the first error of a file
    size_t failures = 0, bytes = 0;
    std::exception_ptr fault;
    std::atomic<size_t> next{0};
    {
        std::vector<std::jthread> workers;
        for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency()); ++i)
        {
            workers.emplace_back([&] {
                for (size_t place; (place = next++) < jobs.size();)
                {
                    const Job& job = jobs[place];
                    std::vector<uint8_t> container;
                    std::string messages;
                    try
                    {
                        const bool compiled = CompilePermutation(job.session, sources, job.permutation, container, messages);
                        const uint64_t module = compiled ? Digest(container.data(), container.size()) : 0;
                        bool first = false;
                        {
                            std::lock_guard guard(lock);
                            entries.push_back({job.key, module});
                            if (compiled)
                                first = modules.insert(module).second;
                            else
                            {
                                ++failures;
                                refused.try_emplace(job.permutation.path, FirstError(messages));
                            }
                            if (first)
                                bytes += container.size();
                            if (entries.size() % 500 == 0)
                            {
                                std::printf("  %zu of %zu\n", entries.size(), jobs.size());
                                std::fflush(stdout);
                            }
                        }
                        if (first)
                            WriteFile(out / PackModule(module), container);
                    }
                    catch (...)
                    {
                        std::lock_guard guard(lock);
                        if (!fault)
                            fault = std::current_exception();
                        next = jobs.size();
                    }
                }
            });
        }
    }
    if (fault)
        std::rethrow_exception(fault);

    for (const auto& [path, error] : refused)
        std::printf("does not compile: %s: %s\n", path.c_str(), error.c_str());
    if (modules.empty())
        throw std::runtime_error("nothing compiled");
    WriteFile(indexPath, WritePackIndex(std::move(entries)));
    std::printf("%zu permutations, %zu modules, %.1f MB, %zu do not compile\n", jobs.size(), modules.size(),
        double(bytes) / (1024 * 1024), failures);
    return 0;
}

int Check(const fs::path& pack, const std::vector<Job>& jobs)
{
    std::string bytes, error;
    if (!ReadFile(pack / "shaders.index", bytes))
        throw std::runtime_error("no pack in " + pack.string());
    PackIndex index;
    if (!index.read(bytes.data(), bytes.size(), error))
        throw std::runtime_error("the pack's index does not read: " + error);

    std::set<uint64_t> modules;
    std::map<std::string, size_t> missing;
    for (const Job& job : jobs)
    {
        const PackEntry* entry = index.find(job.key);
        if (!entry)
            ++missing[job.permutation.path];
        else if (entry->module)
            modules.insert(entry->module);
    }
    size_t damaged = 0;
    for (const uint64_t module : modules)
    {
        const bool whole = ReadFile(pack / PackModule(module), bytes) && Digest(bytes.data(), bytes.size()) == module;
        damaged += !whole;
    }
    for (const auto& [path, count] : missing)
        std::printf("not in the pack: %s, %zu permutations\n", path.c_str(), count);
    if (damaged)
        std::printf("%zu modules of the pack are missing or damaged\n", damaged);
    if (!missing.empty() || damaged)
        return 1;
    std::printf("%zu permutations, all in the pack\n", jobs.size());
    return 0;
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
{
    const fs::path mode = argc > 1 ? argv[1] : argv[0];
    const bool list = mode == "list";
    const int first = list ? 2 : 3; // of the shader folders
    if (argc <= first || (!list && mode != "pack" && mode != "check"))
    {
        std::fputs("usage: GrizzlyShaders pack|check <pack folder> <r3 folder>...\n"
                   "       GrizzlyShaders list <r3 folder>...\n", stderr);
        return 2;
    }
    try
    {
        std::string reason = OptionsFault();
        if (!reason.empty())
            throw std::runtime_error("gvk_shader_options.inl: " + reason);
        if (!LoadCompiler(nullptr, reason))
            throw std::runtime_error("the shader compiler did not load: " + reason);

        const std::vector<fs::path> folders(argv + first, argv + argc);
        const Tree tree(folders);
        Sources sources([&tree](const std::string& path, std::string& text) { return tree.read(path, text); });
        std::map<std::string, std::string> texts;
        const std::vector<Job> jobs = Declare(tree, sources, texts);
        return list ? List(jobs, sources) : mode == "pack" ? Pack(argv[2], jobs, sources) : Check(argv[2], jobs);
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "GrizzlyShaders: %s\n", e.what());
        return 1;
    }
}
