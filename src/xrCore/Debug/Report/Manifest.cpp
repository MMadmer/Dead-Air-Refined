// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Report.h"

#include "xrCore/Cpu.h"
#include "xrCore/Platform/File.h"
#include "xrCore/Platform/Thread.h"
#include "xrCore/Platform/WideText.h"
#include "xrCore/ProductVersion.h"
#include "xrNet/Hash.h"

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
constexpr u64 HASHING_MILLISECONDS = 1500;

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
    xr_string extension = utf8_of(path.extension());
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
            file.modified = ticks_of(time);
        content.loose_bytes += file.size;

        // By the names alone: std::filesystem::relative opens both on the disk. By way of the wide name: a narrow one
        // throws on what the page cannot hold, a Cyrillic folder on a Western system.
        const std::filesystem::path relative = path.lexically_relative(root);
        file.path = sanitizer.apply(Platform::NarrowAnsi((relative.empty() ? path.filename() : relative).generic_wstring()), false);

        content.loose.push_back(std::move(file));
        paths.push_back(path);
    }

    // The player waits for the report. Past the time a file goes with its size and its date alone.
    const u64 until = now_ms() + HASHING_MILLISECONDS;
    for (const bool telling : {true, false})
        for (size_t i = 0; i != paths.size() && now_ms() < until; ++i)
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
            read_state(Platform::native_path(places.content_state), content);
        if (*places.game_data)
            read_loose_files(Platform::native_path(places.game_data), sanitizer, content);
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
    const SystemFacts system = system_facts();
    const ProcessFacts process = process_facts(*facts.game);
    json.object("system", [&]
    {
        json.object("os", [&]
        {
            json.put("name", system.name);
            json.put("major", system.major);
            json.put("minor", system.minor);
            json.put("build", system.build);
            if (!system.distribution.empty())
                json.put("distribution", system.distribution);
            json.put("architecture", "x64");
        });
        json.object("cpu", [&]
        {
            const std::string name = CPU::Name();
            const Platform::Processors processors = Platform::processors();
            json.put("name", name.empty() ? "unknown" : name);
            json.put("physical_cores", processors.cores);
            json.put("logical_processors", processors.threads);
            json.object("features", [&]
            {
                json.put("sse", true);
                json.put("sse2", true);
                json.put("sse4_2", CPU::Has().sse42);
                json.put("avx", CPU::Has().avx);
                json.put("avx2", CPU::Has().avx2);
                json.put("avx512", CPU::Has().avx512);
            });
        });
        json.object("ram", [&]
        {
            json.put("physical_total_bytes", system.memory);
            json.put("physical_available_bytes", system.memory_available);
            json.put("commit_limit_bytes", system.commit_limit);
            json.put("commit_available_bytes", system.commit_available);
        });
        json.object("disk", [&]
        {
            std::error_code error;
            const std::filesystem::space_info space = std::filesystem::space(Platform::native_path(facts.folder), error);
            json.put("total_bytes", error ? 0 : space.capacity);
            json.put("available_bytes", error ? 0 : space.available);
        });
        json.object("uptime", [&]
        {
            json.put("system_ms", system.uptime_ms);
            json.put("session_ms", now_ms() - facts.block->session_start);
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

    json.list("devices", std::span(context.device, std::min<size_t>(context.devices, std::size(context.device))),
        [&](const AttachedDevice& device)
        {
            json.object([&]
            {
                json.put("kind", device.kind);
                json.put("state", device.state);
                json.put("used", device.used);
                json.put("readings_per_second", device.readings);
                json.put("events", device.events);
                json.put("event_age_ms", device.age_ms);
                json.put("event_age_maximum_ms", device.oldest_ms);
            });
        });

    json.object("process", [&]
    {
        json.put("read_bytes", process.read_bytes);
        json.put("write_bytes", process.written_bytes);
        json.put("other_io_bytes", process.other_bytes);
        json.put("handles", process.handles);
        json.put("threads", process.threads);
    });

    json.object("memory", [&]
    {
        const Platform::AddressSpace& space = process.space;
        const Platform::MemoryUse& use = process.memory;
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

const Module* module_at(const Modules& modules, const u64 address)
{
    for (const Module& module : modules)
        if (module.base && address >= module.base && address - module.base < module.size)
            return &module;
    return nullptr;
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

        json.put("created_utc", utc_now(true));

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
                json.put("exception_name", facts.code_name);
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
                if (!module.build_id.empty())
                    json.put("build_id", module.build_id);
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
