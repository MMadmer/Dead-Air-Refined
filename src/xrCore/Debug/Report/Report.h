// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Block.h"

#include "xrCore/Platform/Memory.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// How the reporter makes a report (docs/dead-air/DIAGNOSTIC_REPORTS.md): it looks at the game from outside, one report at a
// time, on one thread. What it asks of the system lies in Platform/<system>/Report.
namespace Report
{
struct Game; // the game's process, as the system lets another one see it

// The engine's texts are in its narrow page, a report is in UTF-8.
xr_string utf8_of(const std::filesystem::path& name);
xr_string utf8_of_ansi(std::string_view text);
// Adds formatted text, of any length.
void append(xr_string& text, pcstr format, ...);
// `parted`: as the standard writes it for people, else for the name of a file.
xr_string utc_now(bool parted);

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
    std::filesystem::path path;
    u64 base{};
    u64 size{};
    // What tells one build of it from another: the time of its link on Windows, the note of the linker on Linux.
    u32 timestamp{};
    xr_string build_id;
};
using Modules = std::vector<Module>; // the program first
// Of a process that has ended nothing but the program is known.
Modules modules_of(const Game& game);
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
Stacks look_at_stacks(const Game& game, const Modules& modules, const Question& question);

struct ThreadLook
{
    u32 id{};
    xr_string name;
    std::vector<u64> addresses; // of its calls, the innermost first
    u32 lock_owner{};           // the thread whose lock it waits for, 0: none
    pcstr doing{};              // of a freeze
};
class StackReader
{
public:
    virtual ~StackReader() = default;
    // The one the question is about comes first; of a freeze every other one but the asker follows.
    virtual std::vector<ThreadLook> threads(const Question& question) = 0;
    // Adds where an address lies: the module, the function, the line, as far as they are known.
    virtual void tell(u64 address, xr_string& text) = 0;
};
// Null when the system lets nobody read them.
std::unique_ptr<StackReader> read_stacks(const Game& game, const Modules& modules);

// The modules, the threads and the map of the memory, without anything that lay in it and without the names of folders.
// `question` of a failure says where it was. False when there is no such file.
bool write_dump(const Game& game, const Modules& modules, const Question& question, pcstr path);

// What the system calls the failure, and where it was.
u32 failure_code(const Question& question);
u64 failure_address(const Question& question);
pcstr failure_name(const Question& question);
// The name of the code a process ended with.
pcstr end_name(u32 code);

struct SystemFacts
{
    pcstr name{};
    u32 major{}, minor{}, build{};
    xr_string distribution; // where there are several
    u64 commit_limit{}, commit_available{};
    u64 memory{}, memory_available{};
    u64 uptime_ms{};
};
SystemFacts system_facts();

struct ProcessFacts
{
    u64 read_bytes{}, written_bytes{}, other_bytes{};
    u32 handles{};
    u32 threads{};
    Platform::AddressSpace space;
    Platform::MemoryUse memory;
};
ProcessFacts process_facts(const Game& game);

struct FileEnd
{
    xr_string bytes;
    u64 size{}; // of the whole file
};
std::filesystem::path home_folder();
// The time of a file as the reports have it: hundreds of nanoseconds since 1601.
u64 ticks_of(std::filesystem::file_time_type time);
// The last `most` bytes of a file that others may write, rename and delete meanwhile. Nothing when it cannot be read.
std::optional<FileEnd> read_file(const std::filesystem::path& path, size_t most);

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
    const Game* game{};
    const Block* block{};
    RuntimeContext context{};
    const Places* places{};
    const Modules* modules{};
    const std::vector<Frame>* stack{};
    // Of a crash.
    u32 code{};
    pcstr code_name{};
    u64 address{};
    u32 thread{}; // 0: the process ended by itself
    // What lies beside the manifest, the empty ones too.
    const File* dump{};
    const std::vector<File>* texts{};
    const std::vector<File>* saves{};
};
xr_string manifest_of(const Facts& facts, const Sanitizer& sanitizer);
} // namespace Report
