// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "EngineUpdate.h"

#include "Inflater.h"
#include "LittleEndian.h"
#include "UpdateArchive.h"
#include "xrNet/Hash.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace
{
using LittleEndian::ReadU16;
using LittleEndian::ReadU32;
using Net::Outcome;
using namespace UpdateArchive;

constexpr std::uint64_t Mask32 = 0xffffffffull;
constexpr std::uint16_t NamesAreUtf8 = 0x0800;
constexpr std::uint64_t MaximumManifestBytes = 1024 * 1024;

void put16(std::string& out, std::uint32_t value)
{
    out.push_back(static_cast<char>(value));
    out.push_back(static_cast<char>(value >> 8));
}

void put32(std::string& out, std::uint32_t value)
{
    put16(out, value);
    put16(out, value >> 16);
}

std::uint32_t crc_of(const void* data, std::size_t size)
{
    return static_cast<std::uint32_t>(crc32_z(0, static_cast<const Bytef*>(data), size));
}
} // namespace

// Writes the patch archive: a plain ZIP.
class EngineUpdate::Archive
{
public:
    explicit Archive(const std::filesystem::path& path) : m_file(path, std::ios::binary | std::ios::trunc) {}

    bool Ok() const { return m_file.good(); }

    void Begin(const Entry& entry)
    {
        m_entry = entry;
        m_entry.header = m_written;
        std::string header;
        put32(header, SignatureLocal);
        put16(header, entry.method == Z_DEFLATED ? 20 : 10);
        put16(header, entry.flags);
        put16(header, entry.method);
        put16(header, entry.time);
        put16(header, entry.date);
        put32(header, entry.crc);
        put32(header, static_cast<std::uint32_t>(entry.packed));
        put32(header, static_cast<std::uint32_t>(entry.size));
        put16(header, static_cast<std::uint32_t>(entry.name.size()));
        put16(header, 0);
        Data(header.data(), header.size());
        Data(entry.name.data(), entry.name.size());
    }

    void Data(const void* data, std::size_t size)
    {
        m_file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
        m_written += size;
    }

    void End() { m_entries.push_back(std::move(m_entry)); }

    // Goes back to before the record that was begun; the next one is written over it.
    void Drop()
    {
        m_written = m_entry.header;
        m_file.seekp(static_cast<std::streamoff>(m_written));
    }

    void Add(Entry entry, const void* data, std::size_t size)
    {
        entry.packed = entry.size = size;
        entry.method = 0;
        entry.crc = crc_of(data, size);
        Begin(entry);
        Data(data, size);
        End();
    }

    // The directory, and the length of the whole.
    std::uint64_t Finish()
    {
        const std::uint64_t place = m_written;
        for (const Entry& entry : m_entries)
        {
            std::string record;
            put32(record, SignatureCentral);
            put16(record, 20);
            put16(record, entry.method == Z_DEFLATED ? 20 : 10);
            put16(record, entry.flags);
            put16(record, entry.method);
            put16(record, entry.time);
            put16(record, entry.date);
            put32(record, entry.crc);
            put32(record, static_cast<std::uint32_t>(entry.packed));
            put32(record, static_cast<std::uint32_t>(entry.size));
            put16(record, static_cast<std::uint32_t>(entry.name.size()));
            put32(record, 0);
            put32(record, 0);
            put32(record, entry.name.ends_with('/') ? 0x10 : 0x20); // a folder, or a file
            put32(record, static_cast<std::uint32_t>(entry.header));
            Data(record.data(), record.size());
            Data(entry.name.data(), entry.name.size());
        }
        std::string end;
        const std::uint64_t size = m_written - place;
        put32(end, SignatureEnd);
        put32(end, 0);
        put16(end, static_cast<std::uint32_t>(m_entries.size()));
        put16(end, static_cast<std::uint32_t>(m_entries.size()));
        put32(end, static_cast<std::uint32_t>(size));
        put32(end, static_cast<std::uint32_t>(place));
        put16(end, 0);
        Data(end.data(), end.size());
        m_file.close();
        return m_file.fail() || place > Mask32 ? 0 : m_written;
    }

private:
    std::ofstream m_file;
    std::uint64_t m_written{};
    Entry m_entry;
    std::vector<Entry> m_entries;
};

EngineUpdate::EngineUpdate(Release release, std::filesystem::path root, std::filesystem::path cache)
    : m_release(std::move(release)), m_root(std::move(root)), m_files(cache)
{
    const Asset& archive = m_release.archive;
    m_archive = std::make_unique<RangeStore>(std::move(cache), "archive-" + archive.sha256.substr(0, 16), archive.url, archive.size);
}

EngineUpdate::~EngineUpdate() = default;

bool EngineUpdate::Take(ByteRange range, std::vector<std::uint8_t>& bytes, const std::stop_token& cancel, std::string& error)
{
    switch (m_archive->Fetch(m_files.Client(), range, nullptr, cancel, error))
    {
    case Outcome::Done:
        if (m_archive->Read(range, bytes))
            return true;
        error = "the update cache could not be read";
        return false;
    case Outcome::NoRanges: error = "the server does not answer ranged requests"; return false;
    default: return false;
    }
}

bool EngineUpdate::ReadArchive(const std::stop_token& cancel, std::string& error)
{
    const std::uint64_t size = m_release.archive.size;
    std::vector<Entry> entries;
    if (!UpdateArchive::ReadDirectory(size, [&](ByteRange range, std::vector<std::uint8_t>& bytes, std::string& reason)
            { return Take(range, bytes, cancel, reason); }, entries, error))
        return false;
    std::unordered_map<std::string_view, const Entry*> byName;
    for (const Entry& entry : entries)
    {
        byName.emplace(entry.name, &entry);
        if (entry.Folder() && UpdateArchive::SafePath(std::string_view(entry.name).substr(0, entry.name.size() - 1)))
            m_directories.push_back(entry.name);
    }

    const auto found = byName.find(ManifestName);
    if (found == byName.end() || found->second->size > MaximumManifestBytes ||
        found->second->end - found->second->header > MaximumManifestBytes + 65536)
    {
        error = "the archive holds no manifest";
        return false;
    }
    const Entry& manifestEntry = *found->second;
    std::vector<std::uint8_t> record;
    if (!Take({manifestEntry.header, manifestEntry.end}, record, cancel, error))
        return false;
    const std::uint64_t begin = UpdateArchive::DataStart(record.data());
    std::string manifest;
    const auto take = [&](const std::uint8_t* data, std::size_t length)
    {
        manifest.append(reinterpret_cast<const char*>(data), length);
        return manifest.size() <= manifestEntry.size;
    };
    // Nothing else describes the manifest, so its archive CRC is what it is checked by.
    const bool unpacked = ReadU32(record.data()) == SignatureLocal && begin + manifestEntry.packed <= record.size() &&
        (manifestEntry.method ? Inflater().Feed(record.data() + begin, static_cast<std::size_t>(manifestEntry.packed), take) :
                                take(record.data() + begin, static_cast<std::size_t>(manifestEntry.packed)));
    if (!unpacked || manifest.size() != manifestEntry.size || crc_of(manifest.data(), manifest.size()) != manifestEntry.crc)
    {
        error = "the archive's manifest is damaged";
        m_archive->Forget({0, size});
        return false;
    }

    Manifest declared;
    if (!UpdateArchive::ParseManifest(manifest, declared, error))
        return false;
    if (declared.Patch() || declared.version != m_release.version)
    {
        error = "the archive's manifest is not the full manifest of " + m_release.version;
        return false;
    }
    m_rows = std::move(declared.rows);
    const std::vector<Row>& rows = declared.files;
    m_declared = rows.size();

    // A file of a size the release does not name can only be what a patch starts from.
    std::unordered_set<std::uint64_t> sizes;
    for (const Row& row : rows)
        sizes.insert(row.size);
    const bool patches = !m_release.pack.name.empty();

    // What the installation already holds is what it hashes to; nothing is taken on trust.
    std::vector<std::pair<const Entry*, const Row*>> differing;
    for (const Row& row : rows)
    {
        const auto entry = byName.find(row.path);
        if (entry == byName.end() || entry->second->size != row.size)
        {
            error = "the archive does not hold " + row.path + " as its manifest declares";
            return false;
        }
        if (entry->second->packed >= Mask32 || row.size >= Mask32)
        {
            error = "the archive holds a file too large for a patch: " + row.path;
            return false;
        }
        const std::filesystem::path local = m_root / PathOf(row.path);
        std::error_code missing;
        const std::uint64_t held = std::filesystem::is_regular_file(local, missing) ? std::filesystem::file_size(local, missing) : 0;
        const bool useful = !missing && (sizes.contains(held) || (held && patches && held <= UpdatePack::MaximumFile));
        const std::string hash = useful ? Net::HashFile(local, cancel) : std::string{};
        if (cancel.stop_requested())
        {
            error = "cancelled";
            return false;
        }
        if (!hash.empty())
            m_files.Hold(hash, local);
        if (hash != row.sha256)
            differing.emplace_back(entry->second, &row);
    }
    std::ranges::sort(differing, {}, [](const auto& file) { return file.first->header; });
    for (const auto& [entry, row] : differing)
    {
        m_files.Add({.name = row->path, .sha256 = row->sha256, .size = row->size, .local = m_root / PathOf(row->path),
            .archive = m_archive.get(), .record = {entry->header, entry->end}});
        m_entries.push_back(*entry);
    }
    error.clear();
    return true;
}

bool EngineUpdate::Prepare(const std::stop_token& cancel, std::string& error)
{
    if (!ReadArchive(cancel, error))
        return false;
    m_files.ReadPack(m_release.pack, m_release.elsewhere, cancel);
    m_files.Choose(cancel);
    if (cancel.stop_requested())
    {
        error = "cancelled";
        return false;
    }
    return true;
}

std::uint64_t EngineUpdate::SpaceNeeded() const
{
    std::uint64_t bytes = DownloadBytes();
    for (std::size_t index = 0; index != m_entries.size(); ++index)
        bytes += m_files.Files()[index].how == UpdateFiles::File::How::Record ? m_entries[index].packed : m_entries[index].size;
    return bytes;
}

bool EngineUpdate::WriteRecord(const Entry& entry, const std::string& sha256, Archive& archive, std::string& error) const
{
    error = entry.name + " is damaged in the archive";
    std::vector<std::uint8_t> header;
    if (!m_archive->Read({entry.header, entry.header + LocalHeaderBytes}, header) || ReadU32(header.data()) != SignatureLocal)
        return false;
    const std::uint64_t names = entry.header + LocalHeaderBytes;
    const std::uint64_t begin = entry.header + UpdateArchive::DataStart(header.data());
    std::vector<std::uint8_t> name;
    if (begin + entry.packed > entry.end || !m_archive->Read({names, names + ReadU16(header.data() + 26)}, name) ||
        !std::ranges::equal(name, entry.name, [](std::uint8_t a, char b) { return a == static_cast<std::uint8_t>(b); }))
        return false;

    // The record goes into the patch as it is, and what is in it is checked as it passes.
    Entry out = entry;
    out.flags &= NamesAreUtf8;
    archive.Begin(out);
    if (!UpdateFiles::ReadRecord(*m_archive, {begin, begin + entry.packed}, entry.method != 0, entry.size, sha256,
            [&](const std::uint8_t* data, std::size_t size) { archive.Data(data, size); return archive.Ok(); }, {}))
    {
        archive.Drop();
        return false;
    }
    archive.End();
    error.clear();
    return true;
}

bool EngineUpdate::Write(std::size_t index, Archive& archive, std::string& error) const
{
    const UpdateFiles::File& file = m_files.Files()[index];
    if (file.how == UpdateFiles::File::How::Record)
        return WriteRecord(m_entries[index], file.sha256, archive, error);
    // The directory's checksum is of this very content, or the hash does not agree either.
    Entry entry = m_entries[index];
    entry.flags &= NamesAreUtf8;
    entry.method = 0;
    entry.packed = entry.size;
    archive.Begin(entry);
    if (!m_files.Make(file, [&](const std::uint8_t* data, std::size_t size) { archive.Data(data, size); return archive.Ok(); }, error))
    {
        archive.Drop();
        return false;
    }
    archive.End();
    return true;
}

EngineUpdate::Result EngineUpdate::Build(const std::string& installed, const std::filesystem::path& archive, std::string& digest,
    UpdateFiles::Progress progress, const std::stop_token& cancel, std::string& error)
{
    if (m_files.Fetch(m_files.Files(), progress, cancel, error) != Net::Outcome::Done)
        return Result::Interrupted;

    std::error_code ignored;
    std::filesystem::create_directories(archive.parent_path(), ignored);
    std::uint64_t written = 0;
    {
        Archive out(archive);
        for (const std::string& name : m_directories)
        {
            Entry folder;
            folder.name = name;
            out.Add(std::move(folder), nullptr, 0);
        }
        for (std::size_t index = 0; index != m_entries.size(); ++index)
        {
            for (unsigned attempt = 0; !Write(index, out, error); ++attempt)
            {
                if (!out.Ok())
                    error = "could not write the update archive";
                if (cancel.stop_requested())
                    return Result::Interrupted;
                UpdateFiles::File& file = m_files.Files()[index];
                if (!out.Ok() || (attempt && file.how == UpdateFiles::File::How::Record))
                    return Result::Failed;
                if (m_files.FetchAgain(file, attempt != 0, progress, cancel, error) != Net::Outcome::Done)
                    return Result::Interrupted;
            }
        }

        // The manifest of a patch: the release's file set, cut against the installed version.
        const std::string manifest = "schema=dead-air-refined.update/2\nversion=" + m_release.version +
            "\nkind=patch\nbase=" + installed + "\n" + m_rows;
        Entry entry;
        entry.name = ManifestName;
        out.Add(std::move(entry), manifest.data(), manifest.size());
        written = out.Finish();
    }
    std::error_code failure;
    if (written && std::filesystem::file_size(archive, failure) != written)
        // A record dropped at the very end may have left bytes behind the directory.
        std::filesystem::resize_file(archive, written, failure);
    digest = written && !failure ? Net::HashFile(archive, cancel) : std::string{};
    if (digest.empty())
    {
        std::filesystem::remove(archive, ignored);
        const bool cancelled = cancel.stop_requested();
        error = cancelled ? "cancelled" : "could not write the update archive";
        return cancelled ? Result::Interrupted : Result::Failed;
    }
    error.clear();
    return Result::Done;
}

std::uint64_t EngineUpdate::WholeBytes() const { return m_archive->Missing({0, m_release.archive.size}); }

bool EngineUpdate::FetchWhole(const std::filesystem::path& archive, std::atomic<std::uint64_t>& progress,
    const std::stop_token& cancel, std::string& error)
{
    const ByteRange whole{0, m_release.archive.size};
    std::error_code ignored;
    std::filesystem::create_directories(archive.parent_path(), ignored);
    for (unsigned attempt = 0; attempt != 2; ++attempt)
    {
        if (m_files.FetchWhole(*m_archive, progress, cancel, error) != Net::Outcome::Done)
            return false;
        Net::Sha256 digest;
        std::ofstream file(archive, std::ios::binary | std::ios::trunc);
        const bool copied = m_archive->Read(whole, [&](const std::uint8_t* data, std::size_t size)
        {
            digest.Append(data, size);
            return !cancel.stop_requested() &&
                file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
        });
        file.close();
        if (copied && !file.fail() && digest.Finish() == m_release.archive.sha256)
        {
            m_archive->Remove();
            return true;
        }
        std::filesystem::remove(archive, ignored);
        if (cancel.stop_requested())
        {
            error = "cancelled";
            return false;
        }
        if (!copied || file.fail())
        {
            error = "could not write the update archive";
            return false;
        }
        error = "the update archive does not match its published checksum";
        m_archive->Forget(whole);
    }
    return false;
}
