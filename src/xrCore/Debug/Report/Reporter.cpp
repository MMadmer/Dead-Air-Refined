// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Link.h"
#include "Report.h"

#include "xrCore/Platform/File.h"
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
#include <immintrin.h>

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
        _mm_pause();
    }
    return copy;
}

void begin_at_a_line(xr_string& text)
{
    if (const size_t line = text.find('\n'); line != text.npos)
        text.erase(0, line + 1);
    text.insert(0, "[earlier log data omitted]\n");
}

xr_string text_of(const pcstr path)
{
    std::optional<FileEnd> file = *path ? read_file(Platform::native_path(path), MOST_TEXT) : std::nullopt;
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

    std::optional<FileEnd> file = *path ? read_file(Platform::native_path(path), MOST_TEXT) : std::nullopt;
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
    const std::filesystem::path save = Platform::native_path(main_file);

    // (A file that is not there has the least time of all.)
    const auto times = [&]
    {
        std::array<std::filesystem::file_time_type, std::size(parts)> result;
        std::error_code error;
        for (size_t i = 0; i < std::size(parts); ++i)
            result[i] = std::filesystem::last_write_time(std::filesystem::path(save).replace_extension(parts[i].first), error);
        return result;
    };
    const auto before = times();
    for (size_t i = 0; i < std::size(parts); ++i)
    {
        const auto& [extension, name] = parts[i];
        if (std::optional<FileEnd> file = read_file(std::filesystem::path(save).replace_extension(extension), std::numeric_limits<size_t>::max()))
            saves.push_back({name, std::move(file->bytes)});
        else if (!i || before[i] != std::filesystem::file_time_type::min())
            return {};
    }
    if (times() != before)
        return {};
    for (File& file : saves)
        file.sha256 = Net::HashText(file.bytes.data(), file.bytes.size());
    return saves;
}

struct OldReport
{
    std::filesystem::path path;
    std::filesystem::file_time_type time;
};

// Leaves the newest reports in the folder, and nothing a report that was cut off left behind.
void rotate(const pcstr folder)
{
    std::vector<OldReport> reports;
    std::error_code error;
    for (const std::filesystem::directory_entry& file : std::filesystem::directory_iterator(Platform::native_path(folder), error))
    {
        const std::string name = Platform::engine_name(file.path().filename());
        if (!(name.starts_with(REPORT_PREFIX) || name.starts_with(LEGACY_PREFIX)) || !file.is_regular_file(error))
            continue;
        if (name.find(".tmp") != name.npos)
            std::filesystem::remove(file.path(), error);
        else if (name.ends_with(".zip"))
            reports.push_back({file.path(), file.last_write_time(error)});
    }

    std::ranges::sort(reports, std::ranges::greater{}, &OldReport::time);
    for (size_t i = MOST_REPORTS; i < reports.size(); ++i)
        std::filesystem::remove(reports[i].path, error);
}

xr_string new_id()
{
    u32 random = 0;
    if (!Net::RandomBytes({reinterpret_cast<u8*>(&random), sizeof(random)}))
        random = static_cast<u32>(std::chrono::steady_clock::now().time_since_epoch().count());
    string64 id;
    xr_sprintf(id, "%s-%08x", utc_now(false).c_str(), random);
    return id;
}

bool pack(const pcstr path, const std::initializer_list<std::span<const File>> groups)
{
    // By the engine's name of it.
    zlib_filefunc64_def files_by_name;
    fill_fopen64_filefunc(&files_by_name);
    files_by_name.zopen64_file = [](voidpf, const void* const name, int) -> voidpf {
        return Platform::open_file(static_cast<pcstr>(name), "wb");
    };
    const zipFile archive = zipOpen2_64(path, APPEND_STATUS_CREATE, nullptr, &files_by_name);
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

void make_report(const Game& game, const Block& block, const Question& question, const std::optional<u32> end, Made& made)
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
        xr_sprintf(line, "! the process ended by itself with 0x%08x (%s)\n", *end, end_name(*end));
        made.told = line;
    }
    if (!stacks.told.empty())
        made.told = std::move(stacks.told);

    std::error_code error;
    std::filesystem::create_directories(Platform::native_path(places.reports), error);

    const xr_string id = new_id();
    const pcstr prefix = question.kind == Kind::Crash ? CRASH_PREFIX : question.kind == Kind::Hang ? HANG_PREFIX : SESSION_PREFIX;
    const xr_string base = in_folder(places.reports, prefix + id);

    // A failure without a dump is a failure still: its stack and its log say most of it.
    File dump{"session.dmp"};
    const xr_string dump_file = base + ".tmp.dmp";
    if (!end && write_dump(game, modules, question, dump_file.c_str()))
    {
        if (std::optional<FileEnd> file = read_file(Platform::native_path(dump_file.c_str()), std::numeric_limits<size_t>::max()))
            dump.bytes = std::move(file->bytes);
        dump.sha256 = Net::HashText(dump.bytes.data(), dump.bytes.size());
        Platform::remove_file(dump_file.c_str());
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
    facts.game = &game;
    facts.block = &block;
    facts.context = context;
    facts.places = &places;
    facts.modules = &modules;
    facts.stack = &stacks.frames;
    if (question.kind == Kind::Crash)
    {
        facts.code = end ? *end : failure_code(question);
        facts.code_name = end ? end_name(*end) : failure_name(question);
        facts.address = end ? 0 : failure_address(question);
    }
    facts.thread = question.thread;
    facts.dump = &dump;
    facts.texts = &texts;
    facts.saves = &saves;
    const File manifest{"report.json", manifest_of(facts, sanitizer)};

    const xr_string whole = base + ".zip", part = base + ".tmp.zip";
    if (pack(part.c_str(), {{&manifest, 1}, {&dump, 1}, texts, saves}) &&
        Platform::flush_to_disk(part.c_str()) && !Platform::rename(part.c_str(), whole.c_str(), true))
        made.path = whole;
    else
        Platform::remove_file(part.c_str());
    rotate(places.reports);
}

// `end` is what a game that asked nothing any more ended with.
Made report(const Game& game, const Block& block, const Question& question, const std::optional<u32> end)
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

} // namespace

int serve(const Post& post)
{
    Block& block = *post.block;
    bool crash_told = false;
    for (;;)
    {
        Platform::trim_memory();
        if (wait_for_game() != Sign::given)
        {
            if (const std::optional<u32> end = crash_told ? std::nullopt : fatal_end_of(*post.game))
            {
                Question ended{};
                ended.kind = Kind::Crash;
                report(*post.game, block, ended, end);
            }
            return EXIT_SUCCESS;
        }

        const u32 number = block.asked.load(std::memory_order_acquire);
        if (number != block.answered.load(std::memory_order_relaxed))
        {
            const Question asked = block.question;
            give_way(asked.kind == Kind::Session);
            crash_told |= asked.kind == Kind::Crash;
            const Made made = report(*post.game, block, asked, {});
            block.answer.written = !made.path.empty();
            copy_text(block.answer.path, made.path.c_str());
            copy_text(block.answer.told, made.told.c_str());
            block.answered.store(number, std::memory_order_release);
            sign_to_game();
        }
        if (block.leave.load(std::memory_order_acquire))
            return EXIT_SUCCESS;
    }
}
} // namespace Report
