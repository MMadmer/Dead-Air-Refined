// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Report.h"
#include "../ProcessMemory.h"

#include "xrCore/Cpu.h"
#include "xrCore/Platform/System.h"
#include "xrCore/ProductVersion.h"
#include "xrNet/Hash.h"

#include <intrin.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <span>
#include <type_traits>

namespace Report
{
namespace
{
constexpr u64 MOST_HASHED_BYTES = 16 * 1024 * 1024; // of a loose file that is no program and no text
constexpr ULONGLONG HASHING_MILLISECONDS = 1500;

// JSON as it is told, from the first word to the last.
class Json
{
public:
    void name(const pcstr key)
    {
        value(key);
        m_text += ':';
        m_first = true;
    }

    template <typename Value>
    void value(const Value& it)
    {
        separate();
        if constexpr (std::is_same_v<Value, bool>)
            m_text += it ? "true" : "false";
        else if constexpr (std::is_integral_v<Value>)
            number(it);
        else if constexpr (std::is_floating_point_v<Value>)
            number(std::isfinite(it) ? it : Value{}, std::chars_format::fixed, 3);
        else if constexpr (std::is_null_pointer_v<Value>)
            m_text += "null";
        else
            quoted(it);
    }
    template <typename Value>
    void put(const pcstr key, const Value& it)
    {
        name(key);
        value(it);
    }
    void put_hex(const pcstr key, const u64 it)
    {
        string32 text;
        xr_sprintf(text, "0x%llx", it);
        put(key, text);
    }

    template <typename Members>
    void object(const Members& members)
    {
        separate();
        m_text += '{';
        m_first = true;
        members();
        m_text += '}';
        m_first = false;
    }
    template <typename Members>
    void object(const pcstr key, const Members& members)
    {
        name(key);
        object(members);
    }
    // Each of `items` is told by `tell`, one value.
    template <typename Items, typename Tell>
    void list(const pcstr key, const Items& items, const Tell& tell)
    {
        name(key);
        separate();
        m_text += '[';
        m_first = true;
        for (const auto& item : items)
            tell(item);
        m_text += ']';
        m_first = false;
    }

    xr_string& text() { return m_text; }

private:
    xr_string m_text;
    bool m_first{true}; // nothing stands before in its object or list

    void separate()
    {
        if (!m_first)
            m_text += ',';
        m_first = false;
    }

    template <typename... Form>
    void number(Form... form)
    {
        char text[64];
        const auto [end, error] = std::to_chars(std::begin(text), std::end(text), form...);
        m_text += error == std::errc{} ? std::string_view(text, end) : "0";
    }

    void quoted(const std::string_view text)
    {
        m_text += '"';
        for (const char letter : text)
            switch (letter)
            {
            case '"': m_text += "\\\""; break;
            case '\\': m_text += "\\\\"; break;
            case '\b': m_text += "\\b"; break;
            case '\f': m_text += "\\f"; break;
            case '\n': m_text += "\\n"; break;
            case '\r': m_text += "\\r"; break;
            case '\t': m_text += "\\t"; break;
            default:
                if (static_cast<u8>(letter) >= 0x20)
                    m_text += letter;
                else
                {
                    string16 code;
                    xr_sprintf(code, "\\u%04x", letter);
                    m_text += code;
                }
            }
        m_text += '"';
    }
};

// A text the game says of itself, in its narrow page; "unknown" until it has.
xr_string said(const pcstr text) { return *text ? utf8_of_ansi(text) : xr_string("unknown"); }

u32 link_time(const std::wstring& path)
{
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    IMAGE_DOS_HEADER dos{};
    file.read(reinterpret_cast<char*>(&dos), sizeof(dos));
    if (!file || dos.e_magic != IMAGE_DOS_SIGNATURE)
        return 0;
    struct
    {
        DWORD signature;
        IMAGE_FILE_HEADER header;
    } image{};
    file.seekg(dos.e_lfanew);
    file.read(reinterpret_cast<char*>(&image), sizeof(image));
    return file && image.signature == IMAGE_NT_SIGNATURE ? image.header.TimeDateStamp : 0;
}

u32 physical_core_count()
{
    DWORD bytes = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &bytes);
    std::vector<std::byte> buffer(bytes);
    if (!bytes ||
        !GetLogicalProcessorInformationEx(
            RelationProcessorCore, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &bytes))
        return 0;

    u32 cores = 0;
    for (size_t offset = 0; offset < bytes; ++cores)
        offset += reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data() + offset)->Size;
    return cores;
}

xr_string cpu_name()
{
    std::array<int, 4> registers{};
    __cpuid(registers.data(), 0x80000000);
    if (static_cast<u32>(registers[0]) < 0x80000004)
        return "unknown";

    std::array<char, 49> brand{};
    for (int part = 0; part != 3; ++part)
    {
        __cpuid(registers.data(), 0x80000002 + part);
        memcpy(brand.data() + part * 16, registers.data(), 16);
    }

    const std::string_view name = brand.data();
    const size_t first = name.find_first_not_of(' ');
    return first == name.npos ? "unknown" : xr_string(name.substr(first, name.find_last_not_of(' ') - first + 1));
}

struct SystemVersion
{
    ULONG size;
    ULONG major;
    ULONG minor;
    ULONG build;
    ULONG platform;
    WCHAR service_pack[128];
};

// The version as it is: GetVersionEx tells a program what it was made for.
SystemVersion system_version()
{
    SystemVersion version{sizeof(version)};
    const HMODULE system = GetModuleHandleW(L"ntdll.dll");
    using Get = LONG(WINAPI*)(SystemVersion*);
    if (const auto get = system ? reinterpret_cast<Get>(GetProcAddress(system, "RtlGetVersion")) : nullptr)
        get(&version);
    return version;
}

u32 thread_count(const HANDLE game)
{
    u32 count = 0;
    const DWORD process = GetProcessId(game);
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (all == INVALID_HANDLE_VALUE)
        return 0;
    THREADENTRY32 entry{sizeof(entry)};
    for (BOOL found = Thread32First(all, &entry); found; found = Thread32Next(all, &entry))
        count += entry.th32OwnerProcessID == process;
    CloseHandle(all);
    return count;
}

struct LooseFile
{
    xr_string path;
    u64 size{};
    u64 modified{};
    std::string sha256;
};

// The content of the installation, as far as the disk tells it. An installation whose bundles were refused or whose update
// was cut off fails in other ways than a whole one, and the same failure means another thing there.
struct DiskContent
{
    std::vector<LooseFile> loose;
    u64 loose_bytes{};
    std::string id;
    bool incomplete{};
};

// Scripts, configs, shaders and programs: what a loose file is suspected for first.
bool telling_loose_file(const std::filesystem::path& path)
{
    xr_string extension = utf8_of(path.extension().native());
    for (char& letter : extension)
        letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    constexpr std::string_view telling[]{".script", ".ltx", ".xml", ".ini", ".cfg", ".json", ".lua", ".hlsl", ".ps", ".vs",
        ".gs", ".cs", ".dll", ".exe"};
    return std::ranges::find(telling, std::string_view(extension)) != std::end(telling);
}

void read_state(const std::filesystem::path& folder, DiskContent& content)
{
    std::error_code error;
    content.incomplete = std::filesystem::exists(folder / "content-incomplete.txt", error) && !error;

    std::ifstream manifest(folder / "content-manifest.txt", std::ios::binary);
    for (std::string line; std::getline(manifest, line) && !line.starts_with("[bundles]");)
    {
        constexpr std::string_view key = "content-id=";
        if (!line.starts_with(key))
            continue;
        while (!line.empty() && line.back() == '\r')
            line.pop_back();
        content.id = line.substr(key.size());
        break;
    }
}

void read_loose_files(const std::filesystem::path& root, const Sanitizer& sanitizer, DiskContent& content)
{
    std::error_code error;
    std::vector<std::filesystem::path> paths; // of the loose files, one for one
    for (std::filesystem::recursive_directory_iterator at(
             root, std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && at != end; at.increment(error))
    {
        std::error_code unread;
        if (!at->is_regular_file(unread))
            continue;

        const std::filesystem::path& path = at->path();
        LooseFile file;
        if (const auto size = at->file_size(unread); !unread)
            file.size = size;
        if (const auto time = at->last_write_time(unread); !unread)
            file.modified = static_cast<u64>(time.time_since_epoch().count());
        content.loose_bytes += file.size;

        // By the names alone: std::filesystem::relative opens both on the disk. By way of the wide name: a narrow one
        // throws on what the page cannot hold, a Cyrillic folder on a Western system.
        const std::filesystem::path relative = path.lexically_relative(root);
        file.path = sanitizer.apply(ansi_of((relative.empty() ? path.filename() : relative).generic_wstring()), false);

        content.loose.push_back(std::move(file));
        paths.push_back(path);
    }

    // The player waits for the report. Past the time a file goes with its size and its date alone.
    const ULONGLONG until = GetTickCount64() + HASHING_MILLISECONDS;
    for (const bool telling : {true, false})
        for (size_t i = 0; i != paths.size() && GetTickCount64() < until; ++i)
            if (telling_loose_file(paths[i]) == telling && (telling || content.loose[i].size <= MOST_HASHED_BYTES))
                content.loose[i].sha256 = Net::HashFile(paths[i]);
}

DiskContent content_of(const Places& places, const Sanitizer& sanitizer)
{
    DiskContent content;
    // This walks what the player put on the disk: whatever it throws costs the report the list, not the report.
    try
    {
        if (*places.content_state)
            read_state(places.content_state, content);
        if (*places.game_data)
            read_loose_files(places.game_data, sanitizer, content);
    }
    catch (const std::exception&)
    {
        content.loose.clear();
        content.loose_bytes = 0;
    }
    return content;
}

void tell_session(Json& json, const RuntimeContext& context)
{
    const CrashRuntimeTelemetry& telemetry = context.telemetry;
    json.object("runtime", [&]
    {
        json.put("renderer", said(context.renderer));
        json.put("location", said(context.location));
        json.put("activity", said(context.activity));
        json.put("last_operation", said(context.lastOperation));
        json.put("fps", telemetry.fps);
        json.put("frame_ms", telemetry.frameMilliseconds);
        json.put("render_ms", telemetry.renderMilliseconds);
        json.put("system_cpu_percent", context.systemCpuPercent);
        json.put("process_cpu_percent", context.processCpuPercent);
        json.put("process_read_bytes_per_second", context.processReadBytesPerSecond);
        json.put("process_write_bytes_per_second", context.processWriteBytesPerSecond);
    });

    const SessionLoad& load = context.sessionLoad;
    const auto row = [&](const pcstr name, const auto total, const auto maximum)
    {
        json.object(name, [&]
        {
            using Value = std::remove_const_t<decltype(maximum)>;
            json.put("average", load.samples ? static_cast<Value>(total / load.samples) : Value{});
            json.put("maximum", maximum);
        });
    };
    json.object("session_load", [&]
    {
        json.put("samples", load.samples);
        row("system_cpu_percent", load.systemCpuTotal, load.systemCpuMaximum);
        row("process_cpu_percent", load.processCpuTotal, load.processCpuMaximum);
        json.object("fps", [&]
        {
            json.put("average", load.samples ? static_cast<float>(load.fpsTotal / load.samples) : 0.f);
            json.put("minimum", load.fpsMinimum);
            json.put("maximum", load.fpsMaximum);
        });
        row("frame_ms", load.frameMillisecondsTotal, load.frameMillisecondsMaximum);
        row("render_ms", load.renderMillisecondsTotal, load.renderMillisecondsMaximum);
        row("read_bytes_per_second", load.readBytesPerSecondTotal, load.readBytesPerSecondMaximum);
        row("write_bytes_per_second", load.writeBytesPerSecondTotal, load.writeBytesPerSecondMaximum);
    });
}

void tell_machine(Json& json, const Facts& facts)
{
    const RuntimeContext& context = facts.context;
    const HANDLE game = facts.game;
    const u64 now = GetTickCount64();
    json.object("system", [&]
    {
        json.object("os", [&]
        {
            const SystemVersion version = system_version();
            json.put("name", "Windows");
            json.put("major", version.major);
            json.put("minor", version.minor);
            json.put("build", version.build);
            json.put("architecture", "x64");
        });
        json.object("cpu", [&]
        {
            json.put("name", utf8_of_ansi(cpu_name()));
            json.put("physical_cores", physical_core_count());
            json.put("logical_processors", GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
            json.object("features", [&]
            {
                json.put("sse", true);
                json.put("sse2", true);
                json.put("sse4_2", CPU::HasSSE42);
                json.put("avx", CPU::HasAVX);
                json.put("avx2", CPU::HasAVX2);
                json.put("avx512f", CPU::HasAVX512F);
            });
        });
        json.object("ram", [&]
        {
            MEMORYSTATUSEX memory{sizeof(memory)};
            GlobalMemoryStatusEx(&memory);
            json.put("physical_total_bytes", memory.ullTotalPhys);
            json.put("physical_available_bytes", memory.ullAvailPhys);
            json.put("commit_limit_bytes", memory.ullTotalPageFile);
            json.put("commit_available_bytes", memory.ullAvailPageFile);
        });
        json.object("disk", [&]
        {
            ULARGE_INTEGER available{}, total{};
            GetDiskFreeSpaceExA(facts.folder, &available, &total, nullptr);
            json.put("total_bytes", total.QuadPart);
            json.put("available_bytes", available.QuadPart);
        });
        json.object("uptime", [&]
        {
            json.put("system_ms", now);
            json.put("session_ms", now - facts.block->session_start);
        });
    });

    json.object("gpu", [&]
    {
        json.put("name", said(context.gpuName));
        json.put("vendor_id", context.gpuVendorId);
        json.put("device_id", context.gpuDeviceId);
        json.put_hex("feature_level", context.gpuFeatureLevel);
        json.put_hex("driver_version", context.gpuDriverVersion);
        json.put("dedicated_bytes", context.gpuDedicatedBytes);
        json.put("shared_bytes", context.gpuSharedBytes);
        const CrashGpuMemory memory = facts.block->gpu_memory;
        json.put("local_budget_bytes", memory.localBudget);
        json.put("local_usage_bytes", memory.localUsage);
        json.put("non_local_budget_bytes", memory.nonLocalBudget);
        json.put("non_local_usage_bytes", memory.nonLocalUsage);
    });

    json.object("process", [&]
    {
        IO_COUNTERS io{};
        GetProcessIoCounters(game, &io);
        DWORD handles = 0;
        GetProcessHandleCount(game, &handles);
        json.put("read_bytes", io.ReadTransferCount);
        json.put("write_bytes", io.WriteTransferCount);
        json.put("other_io_bytes", io.OtherTransferCount);
        json.put("handles", handles);
        json.put("threads", thread_count(game));
    });

    json.object("memory", [&]
    {
        const Platform::AddressSpace space = Platform::address_space_of(game);
        const Platform::MemoryUse use = Platform::memory_use_of(game);
        const CrashRuntimeTelemetry& telemetry = context.telemetry;
        json.put("virtual_free_bytes", space.free);
        json.put("largest_free_block_bytes", space.largest_free);
        json.put("virtual_reserved_bytes", space.reserved);
        json.put("virtual_committed_bytes", space.committed);
        json.put("private_bytes", use.own);
        json.put("working_set_bytes", use.resident);
        json.put("mapped_bytes", space.mapped);
        json.put("textures_bytes", telemetry.textureBytes);
        json.put("models_bytes", telemetry.modelBytes);
        json.put("sound_cache_bytes", telemetry.soundBytes);
        json.put("lua_bytes", telemetry.luaBytes);
    });

    json.object("objects", [&]
    {
        const CrashRuntimeTelemetry& telemetry = context.telemetry;
        json.put("alife", telemetry.alifeObjects);
        json.put("online", telemetry.onlineObjects);
        json.put("pending_release", telemetry.pendingReleaseObjects);
    });
}

void tell_content(Json& json, const Facts& facts, const Sanitizer& sanitizer)
{
    const Content& noted = facts.block->content;
    std::vector<pcstr> skipped;
    for (u32 i = 0; i < noted.skipped.load(std::memory_order_acquire); ++i)
        skipped.push_back(noted.skipped_bundle[i]);
    const DiskContent content = content_of(*facts.places, sanitizer);
    json.object("content", [&]
    {
        json.list("archives", std::span(noted.archive, noted.archives.load(std::memory_order_acquire)), [&](const Archive& archive)
        {
            json.object([&]
            {
                json.put("name", sanitizer.apply(archive.name, false));
                json.put("size", archive.size);
                json.put("timestamp", archive.time);
            });
        });
        json.put("loose_total_bytes", content.loose_bytes);
        json.list("loose_files", content.loose, [&](const LooseFile& file)
        {
            json.object([&]
            {
                json.put("path", file.path);
                json.put("size", file.size);
                json.put("modified", file.modified);
                if (!file.sha256.empty())
                    json.put("sha256", file.sha256);
            });
        });
        json.put("content_id", content.id);
        json.put("content_manifest", noted.manifest);
        json.put("content_incomplete", content.incomplete);
        json.list("skipped_bundles", skipped, [&](const pcstr bundle) { json.value(sanitizer.apply(bundle, false)); });
    });
}
} // namespace

Modules modules_of(const HANDLE game)
{
    Modules modules;
    HANDLE all;
    do // (The list may change while the system copies it.)
        all = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetProcessId(game));
    while (all == INVALID_HANDLE_VALUE && GetLastError() == ERROR_BAD_LENGTH);
    if (all != INVALID_HANDLE_VALUE)
    {
        MODULEENTRY32W entry{sizeof(entry)};
        for (BOOL found = Module32FirstW(all, &entry); found; found = Module32NextW(all, &entry))
            modules.push_back({utf8_of(entry.szModule), entry.szExePath, reinterpret_cast<u64>(entry.modBaseAddr), entry.modBaseSize});
        CloseHandle(all);
    }
    if (modules.empty())
    {
        // The reporter is the same program.
        std::wstring path(32768, L'\0');
        path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
        const size_t name = path.find_last_of(L'\\') + 1;
        modules.push_back({utf8_of(std::wstring_view(path).substr(name)), path, 0, Platform::program_image().size()});
    }
    for (Module& module : modules)
        module.timestamp = link_time(module.path);
    return modules;
}

const Module* module_at(const Modules& modules, const u64 address)
{
    for (const Module& module : modules)
        if (module.base && address >= module.base && address - module.base < module.size)
            return &module;
    return nullptr;
}

pcstr exception_name(const u32 code)
{
    switch (code)
    {
    case EXCEPTION_ACCESS_VIOLATION: return "access_violation";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array_bounds_exceeded";
    case EXCEPTION_BREAKPOINT: return "breakpoint";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "datatype_misalignment";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "float_divide_by_zero";
    case EXCEPTION_FLT_INVALID_OPERATION: return "float_invalid_operation";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal_instruction";
    case EXCEPTION_IN_PAGE_ERROR: return "in_page_error";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer_divide_by_zero";
    case EXCEPTION_INT_OVERFLOW: return "integer_overflow";
    case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "noncontinuable_exception";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged_instruction";
    case EXCEPTION_STACK_OVERFLOW: return "stack_overflow";
    // The ones no handler of the process is told of, from ntstatus.h.
    case 0xC0000374: return "heap_corruption";
    case 0xC0000409: return "fast_fail";
    case 0xC0000420: return "assertion_failure";
    case 0xC0000602: return "fail_fast_exception";
    default: return "unknown";
    }
}

xr_string manifest_of(const Facts& facts, const Sanitizer& sanitizer)
{
    const Module* const failed = module_at(*facts.modules, facts.address);
    const Module* const program = facts.modules->data();
    const std::string program_hash = Net::HashFile(program->path);

    Json json;
    json.object([&]
    {
        json.put("schema", "dead-air-refined.session-report/1");
        json.put("report_id", facts.id);
        json.put("type", facts.kind == Kind::Crash ? "crash" : facts.kind == Kind::Hang ? "hang" : "manual");

        SYSTEMTIME utc{};
        GetSystemTime(&utc);
        string64 created;
        xr_sprintf(created, "%04u-%02u-%02uT%02u:%02u:%02uZ", utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute, utc.wSecond);
        json.put("created_utc", created);

        json.object("privacy", [&]
        {
            json.put("anonymous", false);
            json.put("method", "replace-identifiers-preserve-structure");
            constexpr pcstr excluded[]{"command_line", "environment", "player_identity", "raw_stack_memory"};
            json.list("excluded", excluded, [&](const pcstr what) { json.value(what); });
            json.put("save_policy", "verbatim-active-save");
            json.put("path_policy", "module_and_content_names_only");
        });

        json.object("build", [&]
        {
            json.put("product", "Dead Air: Refined");
            json.put("version", DeadAirRefined::Version);
            json.put("architecture", "x64");
            json.put("commit", Core.GetBuildCommit());
            json.put("build_id", Core.GetBuildId());
            if (program_hash.empty())
                json.put("executable_sha256", nullptr);
            else
                json.put("executable_sha256", program_hash);
        });

        if (facts.kind != Kind::Crash)
            json.put("crash", nullptr);
        else
            json.object("crash", [&]
            {
                json.put_hex("exception_code", facts.code);
                json.put("exception_name", exception_name(facts.code));
                if (failed)
                {
                    json.put("module", failed->name);
                    json.put_hex("module_rva", facts.address - failed->base);
                }
                else
                {
                    json.put("module", nullptr);
                    json.put("module_rva", nullptr);
                }
                if (facts.thread)
                    json.put("thread_id", facts.thread);
                else
                    json.put("thread_id", nullptr);
            });

        tell_session(json, facts.context);
        tell_machine(json, facts);

        if (facts.dump->bytes.empty())
            json.put("dump", nullptr);
        else
            json.object("dump", [&]
            {
                json.put("file", facts.dump->name);
                json.put("sha256", facts.dump->sha256);
                json.put("contains_stack_memory", false);
                json.put("contains_data_segments", false);
            });

        std::vector<pcstr> attachments;
        if (!facts.dump->bytes.empty())
            attachments.push_back(facts.dump->name);
        for (const std::vector<File>* files : {facts.texts, facts.saves})
            for (const File& file : *files)
                if (!file.bytes.empty())
                    attachments.push_back(file.name);
        json.list("attachments", attachments, [&](const pcstr name) { json.value(name); });

        if (facts.saves->empty())
            json.put("save", nullptr);
        else
            json.object("save", [&]
            {
                json.list("files", *facts.saves, [&](const File& save)
                {
                    json.object([&]
                    {
                        json.put("file", save.name);
                        json.put("size", save.bytes.size());
                        json.put("sha256", save.sha256);
                    });
                });
            });

        json.list("stack", *facts.stack, [&](const Frame& frame)
        {
            json.object([&]
            {
                json.put("module", frame.module->name);
                json.put_hex("rva", frame.offset);
            });
        });
        json.list("modules", *facts.modules, [&](const Module& module)
        {
            json.object([&]
            {
                json.put("name", module.name);
                json.put("image_size", module.size);
                json.put("timestamp", module.timestamp);
                const std::string hash = &module == program ? program_hash : &module == failed ? Net::HashFile(module.path) : std::string{};
                if (!hash.empty())
                    json.put("sha256", hash);
            });
        });

        tell_content(json, facts, sanitizer);
    });
    return std::move(json.text());
}
} // namespace Report
