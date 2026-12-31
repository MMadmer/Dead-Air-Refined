// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "alife/save_files.h"

#include "base/save_extension_container.h"
#include "base/save_transaction_marker.h"
#include "alife/saved_world.h"
#include "xrCore/DiskFiles.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <format>
#include <mutex>
#include <thread>
#include "base/alife_space.h"

namespace SaveFiles
{
namespace
{
namespace Marker = SaveTransactionMarker;

constexpr pcstr kBackup = ".bak";
constexpr pcstr kDraft = ".tmp";
constexpr pcstr kKept = ".preserved";
constexpr std::array<u32, 3> kLastHad{Marker::previousMainPresent, Marker::previousCustomPresent, Marker::previousSidecarPresent};

// One set changes at a time, whichever thread does it. What it changes the names of files under is `s_names`.
std::mutex s_changing;
std::shared_mutex s_names;
std::atomic<u64> s_changes{};

class Renaming
{
public:
    ~Renaming() { ++s_changes; }

private:
    std::unique_lock<std::shared_mutex> m_names{s_names};
};

std::string numbered(const std::string& name, const u64 id, const pcstr suffix) { return std::format("{}.{:016x}{}", name, id, suffix); }

bool is_there(const std::string& path) { return Platform::file_info(path.c_str()).has_value(); }

// Takes the mark "read only" off a file. False when it has none.
bool unmark(const std::string& path)
{
    using std::filesystem::perms;
    const std::filesystem::path file = Platform::native_path(path.c_str());
    std::error_code error;
    if ((std::filesystem::status(file, error).permissions() & perms::owner_write) != perms::none)
        return false;
    std::filesystem::permissions(file, perms::owner_write, std::filesystem::perm_options::add, error);
    return !error;
}

std::error_code delete_file(const std::string& path)
{
    const auto gone = [&] { return Platform::remove_file(path.c_str()) || !is_there(path); };
    return gone() || (unmark(path) && gone()) ? std::error_code{} : std::make_error_code(std::errc::permission_denied);
}

std::error_code rename_file(const std::string& from, const std::string& to)
{
    const std::error_code error = Platform::rename(from.c_str(), to.c_str(), true);
    return error && unmark(to) ? Platform::rename(from.c_str(), to.c_str(), true) : error;
}

std::error_code flush(const std::string& path)
{
    if (!is_there(path))
        return std::make_error_code(std::errc::no_such_file_or_directory);
    return Platform::flush_to_disk(path.c_str()) ? std::error_code{} : std::make_error_code(std::errc::io_error);
}

// A file nobody looks for under this name yet: its bytes go straight to it, without a draft of its own.
std::error_code write_new(const std::string& path, const std::span<const Platform::Bytes> parts)
{
    const auto failure = [] { return std::error_code(errno ? errno : EIO, std::generic_category()); };
    std::FILE* file = Platform::open_file(path.c_str(), "wb");
    if (!file)
    {
        // (The first save of a player finds no folder of saves.)
        std::error_code error;
        std::filesystem::create_directories(Platform::native_path(path.c_str()).parent_path(), error);
        if (error)
            return error;
        file = Platform::open_file(path.c_str(), "wb");
        if (!file)
            return failure();
    }
    std::error_code error;
    for (const Platform::Bytes part : parts)
        if (!error && std::fwrite(part.data(), 1, part.size(), file) != part.size())
            error = failure();
    if (std::fclose(file) && !error)
        error = failure();
    if (error)
        delete_file(path);
    return error;
}

struct Step
{
    std::string from;
    std::string to; // empty: the file goes
};

// What changes the disk, up to the step a test ends the program at.
class Steps
{
public:
    explicit Steps(const u32 count) : m_left(count) {}

    [[nodiscard]] bool cut_off() const { return m_cut_off; }

    std::error_code make(const Step& step)
    {
        return one([&] { return step.to.empty() ? delete_file(step.from) : rename_file(step.from, step.to); });
    }
    std::error_code write_marker(const Names& names, const Marker::State& state)
    {
        xr_vector<u8> bytes;
        Marker::build(state, bytes);
        return one([&] { return Platform::replace_file(names.marker().c_str(), Platform::bytes_of(bytes), true); });
    }
    std::error_code remove_marker(const Names& names) { return make({names.marker(), {}}); }

private:
    template <typename Change>
    std::error_code one(Change&& change)
    {
        if (!m_left)
        {
            m_cut_off = true;
            return std::make_error_code(std::errc::operation_canceled);
        }
        --m_left;
        return change();
    }

    u32 m_left;
    bool m_cut_off{};
};

bool expected(const Part part, const Marker::State& state) { return part != Scripts || (state.flags & Marker::customDataExpected); }

// The next step towards the new set, by what lies on the disk; none when it is in place.
std::optional<Step> next_forward(const Names& names, const Marker::State& state)
{
    if (!is_there(names.draft(World, state.saveId)))
        return std::nullopt;
    // As long as the new world is a draft, the world of this name is the last one's, and the first to go.
    if (is_there(names[World]))
        return Step{names[World], names.backup(World)};
    for (const Part part : {Scripts, Extension})
    {
        const bool waits = expected(part, state) && is_there(names.draft(part, state.saveId));
        // Beside a draft, or where none is to come, stands the last set's.
        if ((waits || !expected(part, state)) && is_there(names[part]))
            return Step{names[part], names.backup(part)};
        if (waits)
            return Step{names.draft(part, state.saveId), names[part]};
    }
    return Step{names.draft(World, state.saveId), names[World]};
}

// The next step back to the last set, its world last.
std::optional<Step> next_back(const Names& names, const Marker::State& state)
{
    for (const Part part : {Scripts, Extension, World})
    {
        const bool stands = is_there(names[part]);
        const bool is_new = stands && expected(part, state) && !is_there(names.draft(part, state.saveId));
        if (state.flags & kLastHad[part])
        {
            const bool is_last = stands && !is_new && (state.flags & Marker::filesMoved);
            if (!is_last && is_there(names.backup(part)))
                return Step{names.backup(part), names[part]};
        }
        else if (is_new)
            return Step{names[part], {}};
    }
    return std::nullopt;
}

bool unpacks(const std::string& world)
{
    xr_vector<u8> file;
    return read(world, file) == Read::Done && SavedWorld::whole(file);
}

// Whether every part of the new set is there, as a draft or in its place, and belongs to it.
bool new_set_is_whole(const Names& names, const Marker::State& state)
{
    const auto part = [&](const Part which, xr_vector<u8>& file) {
        const std::string draft = names.draft(which, state.saveId);
        return read(is_there(draft) ? draft : names[which], file) == Read::Done;
    };
    xr_vector<u8> world, scripts, extension;
    const bool has_scripts = expected(Scripts, state);
    if (!part(World, world) || !part(Extension, extension) || (has_scripts && !part(Scripts, scripts)))
        return false;
    SaveExtensionContainer::Container container;
    return SaveExtensionContainer::load(extension, SaveExtensionContainer::make_signature(world),
               has_scripts ? SaveExtensionContainer::make_signature(scripts) : SaveExtensionContainer::FileSignature{},
               container) == SaveExtensionContainer::LoadResult::Valid &&
        container.binding.saveId == state.saveId;
}

// The last save's file of the scripts, after a storage script had it.
std::error_code give_scripts_back(const Names& names, const Marker::State& state, Steps& steps)
{
    if (!(state.flags & Marker::previousCustomPresent))
        return steps.make({names[Scripts], {}});
    const std::string kept = numbered(names[Scripts], state.saveId, kKept);
    if (is_there(kept))
        return steps.make({kept, names[Scripts]});
    // The script had not begun, or its file is back already.
    return is_there(names[Scripts]) ? std::error_code{} : std::make_error_code(std::errc::no_such_file_or_directory);
}

Settled settle_marked(const Names& names, const Marker::State& state, Steps& steps)
{
    bool forward = false;
    if (state.flags & Marker::legacyCustomCapture)
    {
        if (give_scripts_back(names, state, steps))
            return Settled::Stuck;
        delete_file(names[Scripts] + kDraft);
    }
    else
    {
        const bool waits = is_there(names.draft(World, state.saveId));
        const bool stands = is_there(names[World]);
        const bool last_had = state.flags & Marker::previousMainPresent;
        if (stands && !waits && unpacks(names[World]))
            forward = true;
        else if (last_had ? !is_there(names.backup(World)) && !(stands && waits) : stands && !waits)
            return Settled::Stuck;
        else
            forward = !last_had && new_set_is_whole(names, state);

        while (const std::optional<Step> step = forward ? next_forward(names, state) : next_back(names, state))
            if (steps.make(*step))
                return Settled::Stuck;
    }
    const Settled settled = forward ? Settled::New : Settled::Last;
    // The drafts say how far the steps came: they go after the marker.
    if (const std::error_code error = steps.remove_marker(names))
    {
        if (!steps.cut_off())
            Msg("! The marker of an ended save stays: '%s' (system error %d)", names.marker().c_str(), error.value());
        return settled;
    }
    discard(names, state.saveId);
    return settled;
}

Settled settle_one(const Names& names, Steps& steps)
{
    if (!is_there(names.marker()))
        return Settled::Nothing;
    const Renaming renaming;
    Marker::State state;
    switch (Marker::read(names.marker().c_str(), state))
    {
    case Marker::ReadResult::Missing: return Settled::Nothing;
    case Marker::ReadResult::Valid: break;
    case Marker::ReadResult::Invalid:
        // A marker that says nothing was cut off as it was written, before the first step.
        if (unpacks(names[World]) && !steps.remove_marker(names))
        {
            Msg("! An unfinished marker of a save is removed: '%s'", names.marker().c_str());
            return Settled::Last;
        }
        [[fallthrough]];
    case Marker::ReadResult::Error:
        Msg("! The marker of an interrupted save cannot be read: '%s'", names.marker().c_str());
        return Settled::Stuck;
    }

    const Settled settled = settle_marked(names, state, steps);
    if (settled == Settled::Stuck)
        Msg("! An interrupted save can neither be ended nor taken back now: '%s'", names[World].c_str());
    else
        Msg("! An interrupted save is %s: '%s'", settled == Settled::New ? "ended" : "taken back", names[World].c_str());
    return settled;
}

// The world's file a draft, of a part or of the marker, belongs to, without its extension; empty for a file of another name.
std::string_view stem_of_draft(std::string_view name)
{
    if (!name.ends_with(kDraft) && !name.ends_with(kKept))
        return {};
    name.remove_suffix(name.size() - name.rfind('.'));
    constexpr size_t kNumber = 1 + 16;
    if (name.ends_with(Marker::suffix))
        name.remove_suffix(std::string_view(Marker::suffix).size());
    else if (name.size() <= kNumber || name[name.size() - kNumber] != '.' ||
        name.find_first_not_of("0123456789abcdef", name.size() - kNumber + 1) != std::string_view::npos)
        return {};
    else
        name.remove_suffix(kNumber);
    for (const pcstr extension : {SAVE_EXTENSION, SAVE_EXTENSION_LEGACY, ".scoc", SaveExtensionContainer::extension})
        if (name.ends_with(extension))
            return name.substr(0, name.rfind('.'));
    return {};
}
} // namespace

Still::Still() : m_names(s_names) {}
Still::Still(const std::try_to_lock_t now) : m_names(s_names, now) {}
u64 changes() { return s_changes; }

Names::Names(const std::string_view world)
{
    m_names[World] = world;
    const std::string_view stem = world.substr(0, world.rfind('.'));
    m_names[Scripts] = std::string(stem) + ".scoc";
    m_names[Extension] = std::string(stem) + SaveExtensionContainer::extension;
}

std::string Names::backup(const Part part) const { return m_names[part] + kBackup; }
std::string Names::draft(const Part part, const u64 id) const { return numbered(m_names[part], id, kDraft); }
std::string Names::marker() const { return m_names[World] + Marker::suffix; }
std::string Names::picture() const { return m_names[World].substr(0, m_names[World].rfind('.')) + ".dds"; }

Read read(const std::string& path, xr_vector<u8>& out)
{
    for (u32 pause = 1;; pause *= 2)
    {
        const DiskRead result = ReadDiskFile(path.c_str(), out, SavedWorld::kMaxSize);
        if (result == DiskRead::Done)
            return Read::Done;
        // (A file that is there and cannot be opened is said to be missing.)
        if (result == DiskRead::Missing && !is_there(path))
            return Read::Missing;
        if (result == DiskRead::TooLarge || pause > 64)
            return Read::Refused;
        std::this_thread::sleep_for(std::chrono::milliseconds(pause));
    }
}

std::error_code write_draft(const std::string& path, const std::span<const Platform::Bytes> parts)
{
    const std::error_code error = write_new(path, parts);
    if (!error)
        Platform::flush_behind(path.c_str());
    return error;
}

void discard(const Names& names, const u64 id)
{
    for (const Part part : kParts)
        delete_file(names.draft(part, id));
}

std::error_code remove(const Names& names)
{
    const std::lock_guard changing(s_changing);
    const Renaming renaming;
    std::error_code first;
    const auto remove_one = [&](const std::string& path) {
        if (const std::error_code error = delete_file(path); error && !first)
            first = error;
    };
    // The marker goes before the backups: nothing is taken back out of them any more.
    remove_one(names.marker());
    for (const Part part : kParts)
    {
        remove_one(names[part]);
        remove_one(names.backup(part));
    }
    remove_one(names.picture());
    return first;
}

std::error_code commit(const Names& names, const NewSet& set, const u32 count)
{
    const std::lock_guard changing(s_changing);
    Steps steps(count);
    const auto refused = [&](const std::error_code error) {
        discard(names, set.id);
        return error;
    };

    if (settle_one(names, steps) == Settled::Stuck)
        return refused(std::make_error_code(std::errc::device_or_resource_busy));

    Marker::State state{set.id, Marker::filesMoved | (set.scripts ? Marker::customDataExpected : 0)};
    for (const Part part : kParts)
    {
        if (expected(part, state))
            if (const std::error_code error = flush(names.draft(part, set.id)))
                return refused(error);
        if (is_there(names[part]))
            state.flags |= kLastHad[part];
        // A backup is of the last set or of none.
        else if (const std::error_code error = delete_file(names.backup(part)))
            return refused(error);
    }

    // Nobody reads the files of a save while their names change: the marker waits for the disk before that.
    if (const std::error_code error = steps.write_marker(names, state))
        return steps.cut_off() ? error : refused(error);
    {
        const Renaming renaming;
        while (const std::optional<Step> step = next_forward(names, state))
        {
            if (const std::error_code error = steps.make(*step))
            {
                if (steps.cut_off())
                    return error;
                Msg("! The disk refuses to give '%s' its name (system error %d)", step->to.c_str(), error.value());
                return settle_marked(names, state, steps) == Settled::New ? std::error_code{} : error;
            }
        }
    }
    // The save is there: a marker that stays is seen through by whoever settles it.
    if (const std::error_code error = steps.remove_marker(names))
    {
        if (steps.cut_off())
            return error;
        Msg("! The marker of an ended save stays: '%s' (system error %d)", names.marker().c_str(), error.value());
    }
    return {};
}

Settled settle(const Names& names, const u32 count)
{
    const std::lock_guard changing(s_changing);
    Steps steps(count);
    return settle_one(names, steps);
}

Swept settle_folder(const std::string& folder)
{
    Swept swept;
    const std::vector<Platform::FolderEntry> entries = Platform::folder_entries(folder.c_str());
    for (const Platform::FolderEntry& entry : entries)
    {
        for (const pcstr extension : {SAVE_EXTENSION, SAVE_EXTENSION_LEGACY})
        {
            if (entry.folder || !entry.name.ends_with(std::string(extension) + Marker::suffix))
                continue;
            const Settled settled = settle(Names(folder + entry.name.substr(0, entry.name.rfind('.'))));
            swept.settled |= settled == Settled::New || settled == Settled::Last;
            swept.stuck |= settled == Settled::Stuck;
        }
    }

    constexpr s64 kHour = 60 * 60;
    const s64 now = std::time(nullptr);
    for (const Platform::FolderEntry& entry : entries)
    {
        const std::string_view stem = stem_of_draft(entry.name);
        if (entry.folder || stem.empty() || now - entry.modified < kHour)
            continue;
        const std::string world = folder + std::string(stem);
        if (!is_there(Names(world + SAVE_EXTENSION).marker()) && !is_there(Names(world + SAVE_EXTENSION_LEGACY).marker()))
            delete_file(folder + entry.name);
    }
    return swept;
}

std::error_code lend_scripts(const Names& names, const u64 id)
{
    const std::lock_guard changing(s_changing);
    Steps steps(kAllSteps);
    if (settle_one(names, steps) == Settled::Stuck)
        return std::make_error_code(std::errc::device_or_resource_busy);

    Marker::State state{id, Marker::legacyCustomCapture};
    if (is_there(names[World]))
        state.flags |= Marker::previousMainPresent;
    const std::string kept = numbered(names[Scripts], id, kKept);
    if (is_there(names[Scripts]))
    {
        state.flags |= Marker::previousCustomPresent;
        xr_vector<u8> last;
        if (read(names[Scripts], last) != Read::Done)
            return std::make_error_code(std::errc::io_error);
        const Platform::Bytes bytes = Platform::bytes_of(last);
        std::error_code error = write_new(kept, {&bytes, 1});
        if (!error)
            error = flush(kept);
        if (error)
        {
            delete_file(kept);
            return error;
        }
    }
    const std::error_code error = steps.write_marker(names, state);
    if (error)
        delete_file(kept);
    return error;
}

std::error_code take_scripts(const Names& names, const u64 id, bool& written)
{
    const std::lock_guard changing(s_changing);
    Steps steps(kAllSteps);
    Marker::State state;
    if (Marker::read(names.marker().c_str(), state) != Marker::ReadResult::Valid || state.saveId != id)
        return std::make_error_code(std::errc::io_error);
    const Renaming renaming;

    // The script of a later storage format wrote the draft itself; others leave a file beside theirs, or theirs.
    const std::string draft = names.draft(Scripts, id);
    std::error_code error;
    for (const std::string& left : {names[Scripts] + kDraft, names[Scripts]})
    {
        if (error || is_there(draft))
            break;
        // Whether there was one is what the move answers: a virus scanner puts an empty file for a moment under the name a file
        // had before it was moved, and a question may meet that.
        error = rename_file(left, draft);
        if (error == std::errc::no_such_file_or_directory)
            error.clear();
    }
    written = is_there(draft);
    if (const std::error_code refused = give_scripts_back(names, state, steps))
        return refused;
    const std::error_code marked = steps.remove_marker(names);
    return error ? error : marked;
}
} // namespace SaveFiles
