// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "fuzz.h"

#include "xrCore/Platform/System.h"

#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>

namespace fuzz
{
namespace
{
Target* g_first;

struct Refused
{
};

// The engine tells the window's owner of a fatal error before anything else: here the reader is left at that point.
class Refusal final : public IWindowHandler
{
public:
    void* GetApplicationWindowHandle() const override { return nullptr; }
    SDL_Window* GetApplicationWindow() override { return nullptr; }
    void OnErrorDialog(bool before) override
    {
        if (before)
            throw Refused();
    }
    void OnFatalError() override {}
};
} // namespace

Target::Target(const char* name_, void (*run_)(Bytes), void (*seed_)(Seeds&))
    : name(name_), run(run_), seed(seed_), next(g_first)
{
    g_first = this;
}

const Target* first() { return g_first; }

const Target* find(std::string_view name)
{
    const Target* target = g_first;
    while (target && target->name != name)
        target = target->next;
    return target;
}

bool run(const Target& target, Bytes bytes)
{
    static Refusal refusal;
    IWindowHandler* const before = xrDebug::GetWindowHandler();
    xrDebug::SetWindowHandler(&refusal);
    bool read = true;
    try
    {
        target.run(bytes);
    }
    catch (const Refused&)
    {
        read = false;
    }
    xrDebug::SetWindowHandler(before);
    return read;
}

void Seeds::add_file(const char* name)
{
    std::ifstream file(std::filesystem::path(GRIZZLY_TESTS_FOLDER) / name, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(file), {}};
    files.emplace_back(bytes.begin(), bytes.end());
}

const std::string& game_folder()
{
    static const std::string folder = [] {
        const std::filesystem::path root = std::filesystem::temp_directory_path() / std::format("grizzly_fuzz_{}", Platform::process_id());
        const std::filesystem::path module = root / "modules" / "foreign";
        std::filesystem::create_directories(module / "levels" / "place");
        for (const char* part : {"configs", "levels", "sounds"})
            std::filesystem::create_directories(root / "gamedata" / part);
        std::filesystem::create_directories(root / "database");
        std::ofstream(module / "mod.ltx") << "[module]\nid = foreign\nmode = *\n";
        std::ofstream(root / "fsgame.ltx") << "$app_data_root$ = false|false|$fs_root$|appdata\\\n"
                                 "$game_data$ = true|false|$fs_root$|gamedata\\\n"
                                 "$game_config$ = true|false|$game_data$|configs\\\n"
                                 "$game_levels$ = true|false|$game_data$|levels\\\n"
                                 "$level$ = false|false|$game_levels$\n";
        FS._initialize(Platform::full_path((root / "fsgame.ltx").string().c_str()).c_str());
        return Platform::full_path((root / "").string().c_str());
    }();
    return folder;
}

const std::string& module_folder()
{
    static const std::string folder = game_folder() + "modules\\foreign\\";
    return folder;
}

void write(const std::string& path, Bytes bytes)
{
    std::ofstream(Platform::native_path(path.c_str()), std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}
} // namespace fuzz
