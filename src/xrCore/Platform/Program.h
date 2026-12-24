// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <filesystem>
#include <span>
#include <string_view>

// This program as others start it, and the programs it starts that live on after it. A std::filesystem::path carries a name or
// an argument in the system's own form, so nothing of it is lost.
namespace Platform
{
// The folder the program's own file is in, and the line the program was started with, as the system keeps it.
[[nodiscard]] std::filesystem::path program_folder();
[[nodiscard]] std::filesystem::path::string_type command_line();

// A name the programs of the user share (`Local\` before it is what Windows calls that). One of them holds it, together with the
// programs it started with it, until the last of these has ended.
class SharedName
{
public:
    // Takes the name when nobody holds it.
    explicit SharedName(pcstr name);
    ~SharedName();
    SharedName(const SharedName&) = delete;
    SharedName& operator=(const SharedName&) = delete;

    [[nodiscard]] bool held() const { return m_handle != Free; }

private:
    friend bool start_program(const std::filesystem::path&, std::span<const std::filesystem::path>, const std::filesystem::path&,
        const SharedName*);

    static constexpr s64 Free = -1;
    s64 m_handle = Free;
};

// Starts a program in `folder`, without a window of a console. It holds `name` as well, from its first moment on.
bool start_program(const std::filesystem::path& program, std::span<const std::filesystem::path> arguments,
    const std::filesystem::path& folder, const SharedName* name = nullptr);
// Starts this program once more in `folder`, by the line it was started with.
bool start_again(const std::filesystem::path& folder);

// Opens an address of the web, in UTF-8, in the user's browser.
bool open_address(std::string_view address);
} // namespace Platform
