// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "UpdateApply.h"

#include "ContentManifest.h"
#include "Platform/Files.h"
#include "UpdateArchive.h"
#include "UpdateJournal.h"
#include "xrNet/Hash.h"
#include "xrNet/Text.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <set>
#include <string_view>
#include <thread>

namespace UpdateApply
{
namespace
{
namespace fs = std::filesystem;
using UpdateArchive::Manifest;
using UpdateArchive::NameOf;
using UpdateArchive::PathOf;
using UpdateArchive::Row;

using Names = std::vector<fs::path>;
using Keys = std::set<std::string>;

std::string key_of(const fs::path& path) { return ContentFiles::Key(NameOf(path)); }

fs::path refusal_of(const fs::path& root) { return root / ".dead-air-x64" / "patch-rejected.txt"; }

bool gone(const fs::path& path)
{
    std::error_code ignored;
    return fs::status(path, ignored).type() == fs::file_type::not_found;
}

// Down to the disk, so that nothing written later stands there without it.
bool write_through(const fs::path& path, const std::string_view text)
{
    ContentFiles::File file(path, ContentFiles::File::Open::Create);
    return file && file.Write(text.data(), text.size()) && file.Flush();
}

bool copy_through(const fs::path& source, const fs::path& target)
{
    std::error_code error;
    fs::copy_file(source, target, fs::copy_options::overwrite_existing, error);
    if (error)
        return false;
    fs::permissions(target, fs::perms::owner_write, fs::perm_options::add, error);
    ContentFiles::File file(target, ContentFiles::File::Open::Continue);
    return file && file.Flush();
}

bool put(const fs::path& source, const fs::path& target)
{
    std::error_code error;
    fs::create_directories(target.parent_path(), error);
    fs::path fresh = target;
    fresh += ".dar-update";
    fs::remove(fresh, error);
    bool placed = copy_through(source, fresh);
    // A scanner that is still reading the old file or the new one lets go in a moment.
    for (unsigned attempt = 0; placed && !ContentFiles::MoveOver(fresh, target); ++attempt)
    {
        placed = attempt != 20 && ContentFiles::Busy();
        if (placed)
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    if (!placed)
        fs::remove(fresh, error);
    return placed;
}

// With the folders it was the last one in.
void take(const fs::path& root, const fs::path& name)
{
    std::error_code error;
    fs::remove(root / name, error);
    for (fs::path folder = name.parent_path(); !folder.empty() && fs::remove(root / folder, error); folder = folder.parent_path())
        ;
}

bool holds(const fs::path& path, const Row& row)
{
    std::error_code error;
    return fs::is_regular_file(path, error) && fs::file_size(path, error) == row.size && !error && Net::HashFile(path) == row.sha256;
}

void add(Names& names, Keys& known, const fs::path& name)
{
    if (known.insert(key_of(name)).second)
        names.push_back(name);
}

// ---- the snapshot ------------------------------------------------------------------------------------------------------------
// The files as they were before the update, and three texts: the names of these files, the names of all that may change, and,
// written last, how many there are of both.

std::string text_of(const Names& names)
{
    std::string text;
    for (const fs::path& name : names)
        text += NameOf(name) + "\r\n";
    return text;
}

std::string mark_of(const std::size_t present, const std::size_t scope) { return std::format("present {}, scope {}", present, scope); }

struct Snapshot
{
    fs::path folder;

    fs::path Files() const { return folder / "files"; }
    fs::path Present() const { return folder / "present-files.txt"; }
    fs::path Scope() const { return folder / "restore-scope.txt"; }
    fs::path Mark() const { return folder / "complete.txt"; }

    // False when a part of it is missing: no later attempt will put the files back from it.
    bool Whole() const
    {
        const Names present = ReadNames(Present());
        std::ifstream input(Mark(), std::ios::binary);
        std::string mark;
        std::getline(input, mark);
        return mark == mark_of(present.size(), ReadNames(Scope()).size()) &&
            std::ranges::none_of(present, [&](const fs::path& name) { return gone(Files() / name); });
    }

    // One rename a file, so that one that is cut off is simply done again.
    bool PutBack(const fs::path& root) const
    {
        Keys present;
        for (const fs::path& name : ReadNames(Present()))
        {
            present.insert(key_of(name));
            std::error_code error;
            if (!fs::equivalent(Files() / name, root / name, error) && !put(Files() / name, root / name))
                return false;
        }
        for (const fs::path& name : ReadNames(Scope()))
            if (!present.contains(key_of(name)))
                take(root, name);
        UpdateJournal::End(root);
        return true;
    }

    void Remove() const
    {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
};

fs::path free_folder(const fs::path& root)
{
    std::ifstream input(root / ".dead-air-x64" / "port-version.txt", std::ios::binary);
    std::string version;
    std::getline(input, version);
    version = Net::Trim(version);
    if (version.empty() || version.find_first_not_of("0123456789.") != std::string::npos)
        version = "unknown";
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    const std::string name = std::format("{:%Y-%m-%d_%H-%M-%S}_{}", now, version);
    fs::path folder = UpdateJournal::Backups(root) / name;
    for (unsigned number = 1; !gone(folder); ++number)
        folder = UpdateJournal::Backups(root) / std::format("{}_{}", name, number);
    return folder;
}

bool make_snapshot(const fs::path& root, const Names& scope, Snapshot& snapshot)
{
    snapshot.folder = free_folder(root);
    std::error_code error;
    fs::create_directories(snapshot.Files(), error);
    Names present;
    for (const fs::path& name : scope)
    {
        const fs::path source = root / name, target = snapshot.Files() / name;
        std::error_code missing;
        if (!fs::is_regular_file(source, missing))
            continue;
        fs::create_directories(target.parent_path(), error);
        // Files are only ever replaced by a rename, so a link keeps the old one for nothing. What the service folder holds is
        // copied: others write into its files where they lie.
        if (!error && !key_of(name).starts_with(".dead-air-x64/"))
            fs::create_hard_link(source, target, error);
        else if (!error)
            error = std::make_error_code(std::errc::not_supported);
        if (error && !copy_through(source, target))
            return false;
        error.clear();
        present.push_back(name);
    }
    return write_through(snapshot.Present(), text_of(present)) && write_through(snapshot.Scope(), text_of(scope)) &&
        write_through(snapshot.Mark(), mark_of(present.size(), scope.size()));
}

// ---- the update --------------------------------------------------------------------------------------------------------------

// Every file has to be accounted for before one is touched: a full archive carries all of them, and what a patch leaves out the
// installation holds with the very same bytes. Nothing may ride along the manifest does not declare.
int check_stage(const fs::path& root, const fs::path& stage, const Manifest& manifest, const Keys& unpacked)
{
    std::size_t packed = 0;
    for (const Row& row : manifest.files)
    {
        const bool came = unpacked.contains(ContentFiles::Key(row.path));
        packed += came;
        if (!came && !manifest.Patch())
            return WrongContents;
        if (!holds((came ? stage : root) / PathOf(row.path), row))
            return came ? WrongContents : PatchDoesNotFit;
    }
    return unpacked.size() == packed + 1 ? Done : WrongContents;
}

int open_archive(const Update& update, const fs::path& stage, Manifest& manifest, Keys& unpacked)
{
    std::string error;
    if (!UpdateArchive::Unpack(update.archive, stage, unpacked, error))
        return BrokenArchive;
    std::ifstream input(stage / UpdateArchive::ManifestName, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(input), {}};
    if (!UpdateArchive::ParseManifest(text, manifest, error) || manifest.version != update.version)
        return WrongContents;
    return check_stage(update.root, stage, manifest, unpacked);
}
} // namespace

std::vector<fs::path> ReadNames(const fs::path& list)
{
    Names names;
    std::ifstream input(list, std::ios::binary);
    for (std::string line; std::getline(input, line);)
    {
        std::string name(Net::Trim(line));
        std::ranges::replace(name, '\\', '/');
        if (UpdateArchive::SafePath(name))
            names.push_back(PathOf(name));
    }
    return names;
}

int Run(const Update& update, const Between& between)
{
    if (!Recover(update.root))
        return NotRecovered;
    std::error_code error;
    if (!fs::is_directory(update.root, error) || !fs::is_regular_file(update.archive, error) ||
        "sha256:" + Net::HashFile(update.archive) != Net::Lowered(update.digest))
        return NoArchive;

    const fs::path stage = update.archive.parent_path() / "stage";
    fs::remove_all(stage, error);
    fs::create_directories(stage, error);
    if (error)
        return NoStage;

    Manifest manifest;
    Keys unpacked;
    if (const int refused = open_archive(update, stage, manifest, unpacked))
    {
        // The release may still be installed by its full archive, which the game fetches then instead of the same patch again.
        const std::string archive = NameOf(update.archive.filename());
        if (manifest.Patch() || archive.ends_with("-Update_Patch.zip") || archive.ends_with("-Update_Delta.zip"))
            write_through(refusal_of(update.root), update.version);
        return refused;
    }

    Names scope;
    Keys known, incoming;
    // (The content is never an update's: the snapshot could not bring back a bundle that was removed here.)
    for (const fs::path& name : update.held)
        if (!ContentManifest::IsBundleName(ContentManifest::PlainName(name)))
            add(scope, known, name);
    const std::size_t held = scope.size();
    for (const Row& row : manifest.files)
    {
        incoming.insert(ContentFiles::Key(row.path));
        add(scope, known, PathOf(row.path));
    }
    for (const fs::path& name : update.records)
    {
        incoming.insert(key_of(name));
        add(scope, known, name);
    }

    Snapshot snapshot;
    if (!make_snapshot(update.root, scope, snapshot) || !UpdateJournal::Begin(update.root, snapshot.folder))
    {
        snapshot.Remove();
        return NoSnapshot;
    }
    // A file that would not go back keeps the snapshot and the journal: the next start tries again.
    const auto roll_back = [&](const int code)
    {
        if (snapshot.PutBack(update.root))
            snapshot.Remove();
        return code;
    };

    for (const Row& row : manifest.files)
        if (unpacked.contains(ContentFiles::Key(row.path)) && !put(stage / PathOf(row.path), update.root / PathOf(row.path)))
            return roll_back(NotLaid);
    for (std::size_t index = 0; index != held; ++index)
        if (!incoming.contains(key_of(scope[index])))
            take(update.root, scope[index]);

    if (between)
    {
        if (const int failed = between(stage))
            return roll_back(failed);
        for (const Row& row : manifest.files)
        {
            const fs::path name = PathOf(row.path);
            const fs::path& from = unpacked.contains(ContentFiles::Key(row.path)) ? stage : snapshot.Files();
            if (!holds(update.root / name, row) && (!put(from / name, update.root / name) || !holds(update.root / name, row)))
                return roll_back(NotSettled);
        }
    }

    UpdateJournal::End(update.root);
    snapshot.Remove();
    fs::remove(refusal_of(update.root), error);
    return Done;
}

bool Recover(const fs::path& root)
{
    if (!UpdateJournal::Unfinished(root))
        return true;
    const Snapshot snapshot{UpdateJournal::Backup(root)};
    if (snapshot.folder.empty() || !snapshot.Whole() || !snapshot.PutBack(root))
        return false;
    snapshot.Remove();
    return true;
}

void Forget(const fs::path& root)
{
    if (!UpdateJournal::Unfinished(root))
        return;
    const Snapshot snapshot{UpdateJournal::Backup(root)};
    UpdateJournal::End(root);
    if (!snapshot.folder.empty())
        snapshot.Remove();
}

std::string FailureText(const fs::path& root, const int code, const bool russian)
{
    const auto said = [&](const std::u8string_view english, const std::u8string_view translated)
    {
        const std::u8string_view text = russian ? translated : english;
        return std::string(text.begin(), text.end());
    };
    const std::string number = said(u8"Error code: ", u8"Код ошибки: ") + std::format("{}.", code);
    if (!UpdateJournal::Unfinished(root))
        return said(u8"The update could not be finished. ", u8"Не удалось завершить обновление. ") + number;

    const Snapshot snapshot{UpdateJournal::Backup(root)};
    const std::string text = !snapshot.folder.empty() && snapshot.Whole() ?
        said(u8"The update was interrupted, and some of the previous files of the game cannot be put back yet: another "
             u8"program is probably using them.\n\nClose the programs that may be using the game's files and start the "
             u8"game again. If this does not help, install Dead Air: Refined into the same folder over the existing files:\n",
            u8"Обновление было прервано, и часть прежних файлов игры пока не удаётся вернуть: вероятно, они заняты "
            u8"другой программой.\n\nЗакройте программы, которые могут использовать файлы игры, и запустите игру снова. "
            u8"Если это не поможет, установите Dead Air: Refined в ту же папку поверх имеющихся файлов:\n") :
        said(u8"The update was interrupted, and the backup of the previous files of the game is incomplete, so they "
             u8"cannot be put back.\n\nInstall Dead Air: Refined into the same folder over the existing files:\n",
            u8"Обновление было прервано, а резервная копия прежних файлов игры неполна, поэтому вернуть их нельзя.\n\n"
            u8"Установите Dead Air: Refined в ту же папку поверх имеющихся файлов:\n");
    return text + UpdateJournal::SetupPage + "\n\n" + number;
}
} // namespace UpdateApply
