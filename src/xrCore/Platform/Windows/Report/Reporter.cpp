// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Report.h"

#include "xrCore/Platform/Memory.h"
#include "xrNet/Crypto.h"
#include "xrNet/Hash.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>

#include <contrib/minizip/zip.h>

// The reporter: the game's own program in a second process, which waits for a question or for the end of the game.
namespace Report
{
namespace
{
constexpr pcstr LEGACY_PREFIX = "dar-crash-";
constexpr size_t MOST_REPORTS = 10;
constexpr size_t MOST_TEXT = 4 * 1024 * 1024;

RuntimeContext context_of(const Block& block)
{
    RuntimeContext copy;
    // A game that failed while it wrote never ends it: what is there is good enough.
    for (u32 attempt = 0; attempt != 1000; ++attempt)
    {
        const u32 before = block.context_version.load(std::memory_order_acquire);
        copy = block.context;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (!(before & 1) && before == block.context_version.load(std::memory_order_relaxed))
            break;
        YieldProcessor();
    }
    return copy;
}

struct Handle
{
    explicit Handle(const HANDLE handle) : value(handle) {}
    ~Handle()
    {
        if (*this)
            CloseHandle(value);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    explicit operator bool() const { return value && value != INVALID_HANDLE_VALUE; }

    HANDLE value;
};

struct FileEnd
{
    xr_string bytes;
    u64 size{}; // of the whole file
};

// The last `most` bytes of a file that others may write, rename and delete meanwhile. Nothing when it cannot be read.
std::optional<FileEnd> read_file(const std::filesystem::path& path, const size_t most)
{
    const Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    LARGE_INTEGER size{};
    if (!file || !GetFileSizeEx(file.value, &size))
        return {};

    FileEnd result{{}, static_cast<u64>(size.QuadPart)};
    result.bytes.resize(static_cast<size_t>(std::min<u64>(result.size, most)));
    LARGE_INTEGER from{};
    from.QuadPart = static_cast<LONGLONG>(result.size - result.bytes.size());
    SetFilePointerEx(file.value, from, nullptr, FILE_BEGIN);
    for (size_t at = 0; at < result.bytes.size();)
    {
        DWORD read = 0;
        const DWORD part = static_cast<DWORD>(std::min<size_t>(result.bytes.size() - at, 1 << 26));
        if (!ReadFile(file.value, result.bytes.data() + at, part, &read, nullptr))
            return {};
        if (!read)
            result.bytes.resize(at);
        at += read;
    }
    return result;
}

void begin_at_a_line(xr_string& text)
{
    if (const size_t line = text.find('\n'); line != text.npos)
        text.erase(0, line + 1);
    text.insert(0, "[earlier log data omitted]\n");
}

xr_string text_of(const pcstr path)
{
    std::optional<FileEnd> file = *path ? read_file(path, MOST_TEXT) : std::nullopt;
    if (!file)
        return {};
    if (file->size > file->bytes.size())
        begin_at_a_line(file->bytes);
    return std::move(file->bytes);
}

// The log's file and the lines it still lacks: the game writes them behind, and a game that failed not at all.
xr_string log_of(const Block& block, const pcstr path)
{
    const LogEnd& log = block.log;
    const u64 stop = log.written.load(std::memory_order_acquire);
    const u64 written = stop - log.file_start.load(std::memory_order_acquire);
    std::vector<char> lines(std::size(log.bytes));
    std::memcpy(lines.data(), log.bytes, lines.size());

    std::optional<FileEnd> file = *path ? read_file(path, MOST_TEXT) : std::nullopt;
    if (!file)
        file.emplace();
    if (file->size > file->bytes.size())
        begin_at_a_line(file->bytes);
    if (file->size >= written)
        return std::move(file->bytes);

    xr_string& text = file->bytes;
    const u64 kept = std::min<u64>(written, lines.size());
    const u64 lacking = std::min(written - file->size, kept);
    if (lacking < written - file->size)
        text += "[log data omitted]\n";
    for (u64 at = stop - lacking; at < stop; ++at)
        text += lines[static_cast<size_t>(at % lines.size())];
    return std::move(text);
}

// The game the player is in: a save's files are one, and are taken as they were at one moment or not at all.
std::vector<File> saves_of(const pcstr main_file)
{
    constexpr std::pair<pcstr, pcstr> parts[]{{".scop", "save.scop"}, {".scoc", "save.scoc"}, {".scov", "save.scov"}};
    std::vector<File> saves;
    if (!*main_file)
        return saves;

    // (A file that is not there has the least time of all.)
    const auto times = [&]
    {
        std::array<std::filesystem::file_time_type, std::size(parts)> result;
        std::error_code error;
        for (size_t i = 0; i < std::size(parts); ++i)
            result[i] = std::filesystem::last_write_time(std::filesystem::path(main_file).replace_extension(parts[i].first), error);
        return result;
    };
    const auto before = times();
    for (size_t i = 0; i < std::size(parts); ++i)
    {
        const auto& [extension, name] = parts[i];
        const std::filesystem::path path = std::filesystem::path(main_file).replace_extension(extension);
        if (std::optional<FileEnd> file = read_file(path, std::numeric_limits<size_t>::max()))
            saves.push_back({name, std::move(file->bytes)});
        else if (!i || before[i] != std::filesystem::file_time_type::min())
            return {};
    }
    if (times() != before)
        return {};
    for (File& save : saves)
        save.sha256 = Net::HashText(save.bytes.data(), save.bytes.size());
    return saves;
}

struct OldReport
{
    xr_string path;
    FILETIME time;
};

// Leaves the newest reports in the folder, and nothing a report that was cut off left behind.
void rotate(const pcstr folder)
{
    std::vector<OldReport> reports;
    WIN32_FIND_DATAA found;
    const HANDLE search = FindFirstFileA(in_folder(folder, "dar-*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
        return;
    do
    {
        const std::string_view name = found.cFileName;
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !(name.starts_with(REPORT_PREFIX) || name.starts_with(LEGACY_PREFIX)))
            continue;
        const xr_string path = in_folder(folder, name);
        if (name.find(".tmp") != name.npos)
            DeleteFileA(path.c_str());
        else if (name.ends_with(".zip"))
            reports.push_back({path, found.ftLastWriteTime});
    } while (FindNextFileA(search, &found));
    FindClose(search);

    std::ranges::sort(reports, [](const OldReport& a, const OldReport& b) { return CompareFileTime(&a.time, &b.time) > 0; });
    for (size_t i = MOST_REPORTS; i < reports.size(); ++i)
        DeleteFileA(reports[i].path.c_str());
}

xr_string new_id()
{
    u32 random = 0;
    if (!Net::RandomBytes({reinterpret_cast<u8*>(&random), sizeof(random)}))
    {
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);
        random = static_cast<u32>(counter.QuadPart ^ GetTickCount64());
    }
    SYSTEMTIME utc{};
    GetSystemTime(&utc);
    string64 id;
    xr_sprintf(id, "%04u%02u%02uT%02u%02u%02uZ-%08x", utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute, utc.wSecond, random);
    return id;
}

bool pack(const pcstr path, const std::initializer_list<std::span<const File>> groups)
{
    const zipFile archive = zipOpen64(path, APPEND_STATUS_CREATE);
    if (!archive)
        return false;
    bool good = true;
    for (const std::span<const File> files : groups)
        for (const File& file : files)
        {
            if (file.bytes.empty() || !good)
                continue;
            const bool large = file.bytes.size() >= std::numeric_limits<u32>::max();
            good = zipOpenNewFileInZip64(archive, file.name, nullptr, nullptr, 0, nullptr, 0, nullptr, Z_DEFLATED,
                       Z_BEST_COMPRESSION, large) == ZIP_OK;
            for (size_t at = 0; good && at < file.bytes.size();)
            {
                const u32 size = static_cast<u32>(std::min<size_t>(file.bytes.size() - at, 1 << 26));
                good = zipWriteInFileInZip(archive, file.bytes.data() + at, size) == ZIP_OK;
                at += size;
            }
            good = good && zipCloseFileInZip(archive) == ZIP_OK;
        }
    return zipClose(archive, nullptr) == ZIP_OK && good;
}

struct Made
{
    xr_string path; // empty: there is none
    xr_string told;
};

void make_report(const HANDLE game, const Block& block, const Question& question, const std::optional<u32> end, Made& made)
{
    const Places places = block.places;
    const Sanitizer sanitizer(places);
    const Modules modules = modules_of(game);

    // The stacks first: whatever else fails, the log says them.
    Stacks stacks;
    if (!end)
        stacks = look_at_stacks(game, modules, question);
    else
    {
        string256 line;
        xr_sprintf(line, "! the process ended by itself with 0x%08x (%s)\n", *end, exception_name(*end));
        made.told = line;
    }
    if (!stacks.told.empty())
        made.told = std::move(stacks.told);

    std::error_code error;
    std::filesystem::create_directories(places.reports, error);

    const xr_string id = new_id();
    const pcstr prefix = question.kind == Kind::Crash ? CRASH_PREFIX : question.kind == Kind::Hang ? HANG_PREFIX : SESSION_PREFIX;
    const xr_string base = in_folder(places.reports, prefix + id);

    // A failure without a dump is a failure still: its stack and its log say most of it.
    File dump{"session.dmp"};
    const xr_string dump_file = base + ".tmp.dmp";
    if (!end && write_dump(game, question, dump_file.c_str()))
    {
        if (std::optional<FileEnd> file = read_file(dump_file.c_str(), std::numeric_limits<size_t>::max()))
            dump.bytes = std::move(file->bytes);
        dump.sha256 = Net::HashText(dump.bytes.data(), dump.bytes.size());
        DeleteFileA(dump_file.c_str());
    }

    const RuntimeContext context = context_of(block);
    const std::vector<File> saves = saves_of(context.savePath);
    const std::vector<File> texts{
        {"session.log", sanitizer.apply(log_of(block, places.log) + made.told, false)},
        {"user.ltx", sanitizer.apply(text_of(places.user_config), true)},
        {"fsgame.ltx", sanitizer.apply(text_of(places.fs_config), true)},
    };

    Facts facts;
    facts.kind = question.kind;
    facts.id = id;
    facts.folder = places.reports;
    facts.game = game;
    facts.block = &block;
    facts.context = context;
    facts.places = &places;
    facts.modules = &modules;
    facts.stack = &stacks.frames;
    facts.code = end ? *end : question.exception.ExceptionCode;
    facts.address = reinterpret_cast<u64>(question.exception.ExceptionAddress);
    facts.thread = question.thread;
    facts.dump = &dump;
    facts.texts = &texts;
    facts.saves = &saves;
    const File manifest{"report.json", manifest_of(facts, sanitizer)};

    const xr_string whole = base + ".zip", part = base + ".tmp.zip";
    if (pack(part.c_str(), {{&manifest, 1}, {&dump, 1}, texts, saves}) &&
        MoveFileExA(part.c_str(), whole.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        made.path = whole;
    else
        DeleteFileA(part.c_str());
    rotate(places.reports);
}

// `end` is what a game that asked nothing any more ended with.
Made report(const HANDLE game, const Block& block, const Question& question, const std::optional<u32> end)
{
    Made made;
    try
    {
        make_report(game, block, question, end, made);
    }
    catch (const std::exception&)
    {
        // What was made by then is the answer.
    }
    return made;
}

// A failure that ended the process past every handler in it. The end of a console, of a session or of the system is none.
bool is_failure(const u32 end)
{
    constexpr u32 by_console = 0xC000013A, at_shutdown = 0xC000026B, by_shutdown = 0xC0000142;
    return end >= 0xC0000000 && end < 0xC0010000 && end != by_console && end != at_shutdown && end != by_shutdown;
}
} // namespace

int serve(const HANDLE memory, const HANDLE question, const HANDLE answer, const HANDLE game)
{
    // Whatever becomes of the reporter, it shows no window.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);

    auto* const block = static_cast<Block*>(MapViewOfFile(memory, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Block)));
    if (!block)
        return EXIT_FAILURE;

    bool crash_told = false;
    for (;;)
    {
        Platform::trim_memory();
        const HANDLE signs[]{question, game};
        const DWORD sign = WaitForMultipleObjects(2, signs, FALSE, INFINITE);
        if (sign == WAIT_OBJECT_0)
        {
            const u32 number = block->asked.load(std::memory_order_acquire);
            if (number != block->answered.load(std::memory_order_relaxed))
            {
                const Question asked = block->question;
                // A game that runs has the processor before its reporter; one that stands waits for it.
                SetPriorityClass(GetCurrentProcess(), asked.kind == Kind::Session ? BELOW_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
                crash_told |= asked.kind == Kind::Crash;
                const Made made = report(game, *block, asked, {});
                block->answer.written = !made.path.empty();
                copy_text(block->answer.path, made.path.c_str());
                copy_text(block->answer.told, made.told.c_str());
                block->answered.store(number, std::memory_order_release);
                SetEvent(answer);
            }
            if (block->leave.load(std::memory_order_acquire))
                return EXIT_SUCCESS;
        }
        else
        {
            DWORD end = 0;
            if (sign == WAIT_OBJECT_0 + 1 && !crash_told && GetExitCodeProcess(game, &end) && is_failure(end))
            {
                Question ended{};
                ended.kind = Kind::Crash;
                report(game, *block, ended, end);
            }
            return EXIT_SUCCESS;
        }
    }
}
} // namespace Report
