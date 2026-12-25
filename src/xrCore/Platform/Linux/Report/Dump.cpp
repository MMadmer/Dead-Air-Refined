// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "../ProcessMemory.h"
#include "Game.h"

#include "xrCore/Platform/File.h"
#include "xrCore/Platform/Thread.h"

#include <array>
#include <cstddef>
#include <cstring>
#include <span>

// The minidump of Windows, which debuggers read of any system: the modules, the threads with their registers, the failure and
// the map of the memory. No memory of the game is in it, and no folder.
namespace Report
{
namespace
{
#pragma pack(push, 4)
struct Place
{
    u32 size, at;
};
struct Header
{
    u32 signature = 0x504D444D; // MDMP
    u32 version = 0xA793;
    u32 streams, directory;
    u32 checksum{}, time{};
    u64 flags = 0x800; // the map of the memory is in it
};
struct Stream
{
    enum Kind : u32
    {
        threads = 3,
        modules = 4,
        failure = 6,
        system = 7,
        memory_map = 16,
    } kind;
    Place place;
};
struct System
{
    u16 architecture = 9; // x64
    u16 level{}, revision{};
    u8 processors{}, product{};
    u32 major{}, minor{}, build{};
    u32 platform = 0x8201; // Linux
    u32 release{};         // a text
    u16 suite{}, reserved{};
    u8 processor[24]{};
};
struct ThreadEntry
{
    u32 id;
    u32 suspended{}, priority_class{}, priority{};
    u64 environment{};
    u64 stack{};
    Place stack_memory{};
    Place registers{};
};
struct ModuleEntry
{
    u64 base;
    u32 size, checksum{}, time{}, name{};
    u32 version[13]{};
    Place build{}, misc{};
    u64 reserved[2]{};
};
struct FailureEntry
{
    u32 thread, reserved{};
    u32 code, flags;
    u64 earlier{}, address;
    u32 arguments{}, reserved_too{};
    u64 argument[15]{};
    Place registers{};
};
struct RangeList
{
    u32 header = 16, entry = 48;
    u64 count;
};
struct Range
{
    u64 base, allocation;
    u32 first_rights{}, reserved{};
    u64 size;
    u32 state, rights, kind, reserved_too{};
};
#pragma pack(pop)
static_assert(sizeof(Header) == 32 && sizeof(System) == 56 && sizeof(ThreadEntry) == 48 && sizeof(ModuleEntry) == 108 &&
    sizeof(FailureEntry) == 168 && sizeof(RangeList) == 16 && sizeof(Range) == 48);

// The registers as the CONTEXT of Windows for this processor has them.
struct Registers
{
    u64 homes[6];
    u32 flags; // which parts are there
    u32 vector_control;
    u16 code, data, extra, fs, gs, stack;
    u32 status;
    u64 debug[6];
    u64 general[16]; // rax rcx rdx rbx rsp rbp rsi rdi r8..r15
    u64 instruction;
    u8 rest[976]; // of the vectors
};
static_assert(sizeof(Registers) == 1232 && offsetof(Registers, instruction) == 248);

Registers registers_of(const gregset_t& values)
{
    Registers result{};
    result.flags = 0x100000 | 1 | 2; // the control ones and the general ones
    const auto segments = static_cast<u64>(values[REG_CSGSFS]);
    result.code = static_cast<u16>(segments);
    result.gs = static_cast<u16>(segments >> 16);
    result.fs = static_cast<u16>(segments >> 32);
    result.stack = static_cast<u16>(segments >> 48);
    result.status = static_cast<u32>(values[REG_EFL]);
    constexpr int order[]{REG_RAX, REG_RCX, REG_RDX, REG_RBX, REG_RSP, REG_RBP, REG_RSI, REG_RDI, REG_R8, REG_R9, REG_R10,
        REG_R11, REG_R12, REG_R13, REG_R14, REG_R15};
    for (size_t i = 0; i < std::size(order); ++i)
        result.general[i] = static_cast<u64>(values[order[i]]);
    result.instruction = static_cast<u64>(values[REG_RIP]);
    return result;
}

class Dump
{
public:
    template <typename Value>
    u32 add(const Value& value) { return add(std::as_bytes(std::span(&value, 1))); }
    u32 add(const std::span<const std::byte> bytes)
    {
        m_bytes.resize((m_bytes.size() + 7) & ~size_t{7});
        const auto at = static_cast<u32>(m_bytes.size());
        m_bytes.insert(m_bytes.end(), bytes.begin(), bytes.end());
        return at;
    }
    // A number of bytes and the letters of two bytes each.
    u32 add_text(const std::filesystem::path& text)
    {
        const std::u16string letters = text.u16string();
        std::vector<std::byte> bytes(sizeof(u32) + (letters.size() + 1) * sizeof(char16_t));
        const u32 size = static_cast<u32>(letters.size() * sizeof(char16_t));
        std::memcpy(bytes.data(), &size, sizeof(size));
        std::memcpy(bytes.data() + sizeof(size), letters.data(), size);
        return add(bytes);
    }
    // How many there are, and then they.
    template <typename Entry>
    void add_list(const Stream::Kind kind, const std::vector<Entry>& entries)
    {
        std::vector<std::byte> bytes(sizeof(u32) + entries.size() * sizeof(Entry));
        const auto count = static_cast<u32>(entries.size());
        std::memcpy(bytes.data(), &count, sizeof(count));
        std::memcpy(bytes.data() + sizeof(count), entries.data(), entries.size() * sizeof(Entry));
        add_stream(kind, bytes);
    }
    void add_stream(const Stream::Kind kind, const std::span<const std::byte> bytes)
    {
        const auto size = static_cast<u32>(bytes.size());
        m_streams.push_back({kind, {size, add(bytes)}});
    }

    bool write(const pcstr path)
    {
        Header header{.streams = static_cast<u32>(m_streams.size()), .directory = add(std::as_bytes(std::span(m_streams)))};
        header.time = static_cast<u32>(std::time(nullptr));
        std::memcpy(m_bytes.data(), &header, sizeof(header));
        return !Platform::replace_file(path, Platform::bytes_of(m_bytes), false);
    }

private:
    std::vector<std::byte> m_bytes{sizeof(Header)};
    std::vector<Stream> m_streams;
};

void add_system(Dump& dump)
{
    const SystemFacts facts = system_facts();
    System system;
    system.processors = static_cast<u8>(std::min(Platform::processors().threads, 255u));
    system.major = facts.major;
    system.minor = facts.minor;
    system.build = facts.build;
    system.release = dump.add_text(facts.distribution.c_str());
    dump.add_stream(Stream::system, std::as_bytes(std::span(&system, 1)));
}

void add_modules(Dump& dump, const Modules& modules)
{
    std::vector<ModuleEntry> entries;
    for (const Module& module : modules)
    {
        ModuleEntry& entry = entries.emplace_back(ModuleEntry{.base = module.base, .size = static_cast<u32>(module.size)});
        entry.name = dump.add_text(module.path.filename());
        if (module.build_id.empty())
            continue;
        std::vector<std::byte> build(sizeof(u32) + module.build_id.size() / 2);
        constexpr u32 kind = 0x4270454C; // the linker's note
        std::memcpy(build.data(), &kind, sizeof(kind));
        for (size_t i = 0; i < module.build_id.size() / 2; ++i)
            build[sizeof(kind) + i] = static_cast<std::byte>(std::stoi(std::string(module.build_id.substr(i * 2, 2)), nullptr, 16));
        entry.build = {static_cast<u32>(build.size()), dump.add(build)};
    }
    dump.add_list(Stream::modules, entries);
}

void add_threads(Dump& dump, const Game& game, const Question& question)
{
    std::vector<ThreadEntry> entries;
    const auto add = [&](const u32 id, const gregset_t& values)
    {
        ThreadEntry entry{.id = id, .stack = static_cast<u64>(values[REG_RSP])};
        entry.registers = {sizeof(Registers), dump.add(registers_of(values))};
        entries.push_back(entry);
        return entry.registers;
    };
    if (question.kind == Kind::Crash)
    {
        const Failure& failure = failure_of(question);
        FailureEntry entry{.thread = question.thread, .code = static_cast<u32>(failure.info.si_signo),
            .flags = static_cast<u32>(failure.info.si_code), .address = reinterpret_cast<u64>(failure.info.si_addr)};
        entry.registers = add(question.thread, failure.registers);
        dump.add_stream(Stream::failure, std::as_bytes(std::span(&entry, 1)));
    }
    else
    {
        const ToldThreads& told = told_threads(game.threads);
        for (const ToldThread& thread : std::span(told.thread).first(std::min<size_t>(told.count, std::size(told.thread))))
            add(thread.id, thread.registers);
    }
    dump.add_list(Stream::threads, entries);
}

// The rights and the kinds in the words of Windows.
void add_memory_map(Dump& dump, const Game& game)
{
    std::vector<Range> ranges;
    Platform::visit_ranges(game.file("").c_str(), [&](const Platform::MappedRange& range) {
        constexpr u32 image = 0x1000000, mapped = 0x40000, own = 0x20000, committed = 0x1000, reserved = 0x2000;
        constexpr u32 rights[]{0x01, 0x02, 0x04, 0x04, 0x10, 0x20, 0x40, 0x40}; // by reading 1, writing 2, running 4
        const u32 may = u32{range.readable} | u32{range.writable} << 1 | u32{range.executable} << 2;
        ranges.push_back({.base = range.from, .allocation = range.from, .size = range.to - range.from, .state = may ? committed : reserved,
            .rights = rights[may], .kind = !range.node ? own : range.executable ? image : mapped});
    });
    const RangeList list{.count = ranges.size()};
    std::vector<std::byte> bytes(sizeof(list) + ranges.size() * sizeof(Range));
    std::memcpy(bytes.data(), &list, sizeof(list));
    std::memcpy(bytes.data() + sizeof(list), ranges.data(), ranges.size() * sizeof(Range));
    dump.add_stream(Stream::memory_map, bytes);
}
} // namespace

bool write_dump(const Game& game, const Modules& modules, const Question& question, const pcstr path)
{
    Dump dump;
    add_system(dump);
    add_modules(dump, modules);
    add_threads(dump, game, question);
    add_memory_map(dump, game);
    return dump.write(path);
}
} // namespace Report
