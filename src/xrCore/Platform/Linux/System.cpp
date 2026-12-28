// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/System.h"

#include "Names.h"
#include "xrCore/Platform/Library.h"

#include <SDL3/SDL_messagebox.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <system_error>

#include <poll.h>
#include <pwd.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

// The linker's own: where the program begins and ends.
extern "C" const char __executable_start, _end;

namespace Platform
{
void start() {}
void stop() {}

std::string program_file()
{
    char name[PATH_MAX];
    const ssize_t length = readlink("/proc/self/exe", name, sizeof(name));
    return length > 0 ? name_of_engine({name, static_cast<size_t>(length)}).value_or("") : "";
}

std::span<const u8> program_image() noexcept
{
    return {reinterpret_cast<const u8*>(&__executable_start), reinterpret_cast<const u8*>(&_end)};
}

std::string working_folder()
{
    char name[PATH_MAX];
    return getcwd(name, sizeof(name)) ? name_of_engine(name).value_or("") : "";
}

std::string user_name()
{
    const passwd* const user = getpwuid(getuid());
    return user ? name_of_engine(user->pw_name).value_or("") : "";
}

std::string computer_name()
{
    char name[HOST_NAME_MAX + 1]{};
    return gethostname(name, HOST_NAME_MAX) ? "" : name;
}

pcstr system_name() noexcept { return "Linux 64-bit"; }

bool reads_russian() noexcept
{
    for (const pcstr name : {"LC_ALL", "LC_MESSAGES", "LANG"})
    {
        const pcstr value = std::getenv(name);
        if (value && *value)
            return !std::strncmp(value, "ru", 2) || !std::strncmp(value, "uk", 2) || !std::strncmp(value, "be", 2);
    }
    return false;
}

Machine this_machine()
{
    const auto said = [](pcstr path) {
        std::string line;
        std::ifstream file(path);
        std::getline(file, line);
        return line;
    };
    return {said("/sys/class/dmi/id/product_uuid"), said("/etc/machine-id")};
}

Assistance assistance()
{
    // GSettings, where GNOME and the desktops made of it keep it. A schema that is not installed ends the program that asks for
    // it, so it is looked up first.
    struct Source;
    struct Schema;
    struct Settings;
    const Library gio{ "libgio-2.0.so.0" };
    if (!gio)
        return {};
    const auto sources = gio.find<Source* (*)()>("g_settings_schema_source_get_default");
    const auto look_up = gio.find<Schema* (*)(Source*, const char*, int)>("g_settings_schema_source_lookup");
    const auto has_key = gio.find<int (*)(Schema*, const char*)>("g_settings_schema_has_key");
    const auto forget = gio.find<void (*)(Schema*)>("g_settings_schema_unref");
    const auto open = gio.find<Settings* (*)(const char*)>("g_settings_new");
    const auto read = gio.find<int (*)(Settings*, const char*)>("g_settings_get_boolean");
    const auto close = gio.find<void (*)(void*)>("g_object_unref");
    Source* const source = sources ? sources() : nullptr;
    if (!source || !look_up || !has_key || !forget || !open || !read || !close)
        return {};
    // Its thread goes on after this.
    gio.stay_loaded();

    const auto asked = [&](const char* id, const char* key)
    {
        Schema* const schema = look_up(source, id, 1);
        if (!schema)
            return false;
        const bool known = has_key(schema, key);
        forget(schema);
        if (!known)
            return false;
        Settings* const settings = open(id);
        const bool value = read(settings, key);
        close(settings);
        return value;
    };
    return {.screen_reader = asked("org.gnome.desktop.a11y.applications", "screen-reader-enabled"),
        .high_contrast = asked("org.gnome.desktop.a11y.interface", "high-contrast")};
}

std::tm local_time(const std::time_t time)
{
    std::tm local{};
    localtime_r(&time, &local);
    return local;
}

std::string error_text(const int code) { return std::system_category().message(code); }
int last_error() noexcept { return errno; }

static bool traced() noexcept
{
    std::FILE* const status = std::fopen("/proc/self/status", "re");
    if (!status)
        return false;
    char line[256];
    int tracer = 0;
    while (std::fgets(line, sizeof(line), status) && std::sscanf(line, "TracerPid: %d", &tracer) != 1)
        ;
    std::fclose(status);
    return tracer != 0;
}

bool debugger_present() noexcept
{
    static std::atomic<s64> s_ask_at{};
    static std::atomic<bool> s_present{};
    constexpr s64 SECOND = 1'000'000'000;
    const s64 now = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    s64 ask_at = s_ask_at.load(std::memory_order_relaxed);
    if (now >= ask_at && s_ask_at.compare_exchange_strong(ask_at, now + SECOND, std::memory_order_relaxed))
        s_present.store(traced(), std::memory_order_relaxed);
    return s_present.load(std::memory_order_relaxed);
}

void debugger_print(pcstr text) noexcept { std::fputs(text, stderr); }

u32 process_id() noexcept { return static_cast<u32>(getpid()); }

bool wait_for_process(const u32 id, const u32 milliseconds)
{
    const int process = static_cast<int>(syscall(SYS_pidfd_open, id, 0));
    if (process < 0)
        return errno == ESRCH;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    pollfd waited{process, POLLIN, 0};
    int answer;
    do
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count();
        answer = poll(&waited, 1, static_cast<int>(std::clamp<s64>(left, 0, INT_MAX)));
    } while (answer < 0 && errno == EINTR);
    close(process);
    return answer > 0;
}

int run_command(const std::string& command, std::string& printed)
{
    std::FILE* const pipe = popen((command + " 2>&1").c_str(), "re");
    if (!pipe)
        return -1;
    char block[4096];
    while (const size_t size = std::fread(block, 1, sizeof(block), pipe))
        printed.append(block, size);
    const int status = pclose(pipe);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

void end_process(const int code) noexcept { _exit(code); }

std::string variable(const pcstr name)
{
    const pcstr value = std::getenv(name);
    return value ? value : "";
}

void set_variable(pcstr name, pcstr value) { *value ? setenv(name, value, true) : unsetenv(name); }

Answer show_failure(void* owner, pcstr title, pcstr text, const bool choice)
{
    // (SDL's window of the program is what the system's form of it is here.)
    constexpr SDL_MessageBoxButtonData kChoice[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, static_cast<int>(Answer::cancel), "Cancel"},
        {0, static_cast<int>(Answer::retry), "Try Again"}, {0, static_cast<int>(Answer::proceed), "Continue"}};
    constexpr SDL_MessageBoxButtonData kNote[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, static_cast<int>(Answer::ok), "OK"}};
    const SDL_MessageBoxData box{SDL_MESSAGEBOX_ERROR, static_cast<SDL_Window*>(owner), title, text,
        static_cast<int>(choice ? std::size(kChoice) : std::size(kNote)), choice ? kChoice : kNote, nullptr};
    int answer = static_cast<int>(Answer::none);
    return SDL_ShowMessageBox(&box, &answer) && answer > 0 ? static_cast<Answer>(answer) : Answer::none;
}
} // namespace Platform
