// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Program.h"

#include <spawn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace Platform
{
namespace
{
constexpr pcstr kSelf = "/proc/self/exe";

// `program` without a folder is looked for where the system's programs are. `held` stays open in it, -1 for none.
bool start_words(pcstr program, std::vector<std::string> words, pcstr folder, const int held)
{
    std::vector<char*> arguments;
    for (std::string& word : words)
        arguments.push_back(word.data());
    arguments.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    // A session of its own: it lives on when the one of this program ends.
    bool ready = !posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID);
    if (folder)
        ready &= !posix_spawn_file_actions_addchdir_np(&actions, folder);
    // Onto itself: the mark that closes it at the start of a program is taken off.
    if (held >= 0)
        ready &= !posix_spawn_file_actions_adddup2(&actions, held, held);
    pid_t process;
    const bool started = ready && !posix_spawnp(&process, program, &actions, &attributes, arguments.data(), environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    return started;
}
} // namespace

std::filesystem::path program_folder()
{
    std::error_code error;
    return std::filesystem::read_symlink(kSelf, error).parent_path();
}

std::filesystem::path::string_type command_line()
{
    std::ifstream file("/proc/self/cmdline", std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

SharedName::SharedName(pcstr name)
{
    // A name without a file: the system forgets it with the last program that has it open.
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const size_t length = std::min(std::strlen(name), sizeof(address.sun_path) - 1);
    std::memcpy(address.sun_path + 1, name, length);
    const int taken = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (taken < 0)
        return;
    if (bind(taken, reinterpret_cast<const sockaddr*>(&address), static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + length)))
        close(taken);
    else
        m_handle = taken;
}

SharedName::~SharedName()
{
    if (held())
        close(static_cast<int>(m_handle));
}

bool start_program(const std::filesystem::path& program, const std::span<const std::filesystem::path> arguments,
    const std::filesystem::path& folder, const SharedName* name)
{
    std::vector<std::string> words{program.native()};
    for (const std::filesystem::path& argument : arguments)
        words.push_back(argument.native());
    return start_words(program.c_str(), std::move(words), folder.c_str(), name && name->held() ? static_cast<int>(name->m_handle) : -1);
}

bool start_again(const std::filesystem::path& folder)
{
    std::vector<std::string> words;
    const std::string line = command_line();
    for (size_t at = 0; at < line.size(); at += words.back().size() + 1)
        words.emplace_back(line.c_str() + at);
    return start_words(kSelf, std::move(words), folder.c_str(), -1);
}

bool open_address(const std::string_view address)
{
    return start_words("xdg-open", {"xdg-open", std::string(address)}, nullptr, -1);
}
} // namespace Platform
