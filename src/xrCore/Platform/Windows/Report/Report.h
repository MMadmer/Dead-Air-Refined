// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Block.h"

#include <string>
#include <string_view>
#include <vector>

// How the reporter makes a report (docs/dead-air/DIAGNOSTIC_REPORTS.md): it looks at the game from outside, one report at a
// time, on one thread.
namespace Report
{
// The system's own texts are wide, the engine's are in its narrow page, a report is in UTF-8.
xr_string utf8_of(std::wstring_view text);
xr_string utf8_of_ansi(std::string_view text);
// '?' stands for what the page cannot hold.
xr_string ansi_of(std::wstring_view text);

// Takes out of a text what says who and where the player is: the names of the user and of the machine, the folders, the names
// of saves, addresses of the network, a command line, and with `secrets` the values of keys that sound like one.
class Sanitizer
{
public:
    explicit Sanitizer(const Places& places);

    // From the narrow page to UTF-8.
    xr_string apply(std::string_view text, bool secrets) const;

private:
    struct Replacement
    {
        xr_string value;
        pcstr marker;
    };
    std::vector<Replacement> m_replacements; // the longest first
};

struct Module
{
    xr_string name;
    std::wstring path;
    u64 base{};
    u64 size{};
    u32 timestamp{};
};
using Modules = std::vector<Module>; // the program first
// Of a process that has ended nothing but the program is known.
Modules modules_of(HANDLE game);
const Module* module_at(const Modules& modules, u64 address);

struct Frame
{
    const Module* module;
    u64 offset;
};
struct Stacks
{
    std::vector<Frame> frames; // of the thread the report is about, in the modules
    xr_string told;            // what the log is to say of them
};
// Of a failure: the stack of its thread, which stands still until the report is there. Of a freeze: of every thread, and who
// waits for whom. Of a running game: of its thread.
Stacks look_at_stacks(HANDLE game, const Modules& modules, const Question& question);

// The modules, the threads and the map of the memory, without anything that lay in it and without the names of folders.
// `question` of a failure says where it was. False when there is no such file.
bool write_dump(HANDLE game, const Question& question, pcstr path);

struct File
{
    pcstr name;
    xr_string bytes;
    std::string sha256;
};
// What a report says beside its attachments.
struct Facts
{
    Kind kind{};
    xr_string id;
    pcstr folder{};
    HANDLE game{};
    const Block* block{};
    RuntimeContext context{};
    const Places* places{};
    const Modules* modules{};
    const std::vector<Frame>* stack{};
    // Of a crash.
    u32 code{};
    u64 address{};
    u32 thread{}; // 0: the process ended by itself
    // What lies beside the manifest, the empty ones too.
    const File* dump{};
    const std::vector<File>* texts{};
    const std::vector<File>* saves{};
};
xr_string manifest_of(const Facts& facts, const Sanitizer& sanitizer);
pcstr exception_name(u32 code);
} // namespace Report
