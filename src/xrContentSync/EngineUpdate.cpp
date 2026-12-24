// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "EngineUpdate.h"

#include "Inflater.h"
#include "xrNet/Hash.h"

#include <algorithm>
#include <charconv>
#include <unordered_map>
#include <unordered_set>

namespace
{
using Net::Outcome;

constexpr std::uint32_t SignatureLocal = 0x04034b50;
constexpr std::uint32_t SignatureCentral = 0x02014b50;
constexpr std::uint32_t SignatureEnd = 0x06054b50;
constexpr std::uint32_t SignatureEnd64 = 0x06064b50;
constexpr std::uint32_t SignatureLocator64 = 0x07064b50;
constexpr std::uint64_t Mask32 = 0xffffffffull;
constexpr std::uint16_t NamesAreUtf8 = 0x0800;
constexpr std::uint32_t LocalHeaderBytes = 30;

// The end of an archive that carries no comment, with the directory of a few hundred files.
constexpr std::uint64_t TailBytes = 16 * 1024;
// An archive of a thousand files has a directory of about a hundred kilobytes; anything far past
// that is not an update archive.
constexpr std::uint64_t MaximumDirectoryBytes = 8 * 1024 * 1024;
constexpr std::uint64_t MaximumEntries = 4096;
constexpr std::uint64_t MaximumManifestBytes = 1024 * 1024;
// The applier refuses more than this many files, so a release with more is not one it can take.
constexpr std::size_t MaximumFiles = 1024;

constexpr char ManifestName[] = "update-manifest.txt";
constexpr std::string_view SchemaFull = "schema=dead-air-refined.update/1";

std::uint16_t le16(const std::uint8_t* data) { return static_cast<std::uint16_t>(data[0] | data[1] << 8); }
std::uint32_t le32(const std::uint8_t* data) { return le16(data) | static_cast<std::uint32_t>(le16(data + 2)) << 16; }
std::uint64_t le64(const std::uint8_t* data) { return le32(data) | static_cast<std::uint64_t>(le32(data + 4)) << 32; }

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

std::filesystem::path path_of(std::string_view utf8)
{
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

// The applier's own rule (DeadAirUpdater.cpp, safe_relative_path), so a manifest it would refuse
// is refused here before anything is downloaded for it.
bool safe_path(std::string_view path)
{
    if (path.empty() || path.front() == '/' || path.find_first_of(":\\") != std::string_view::npos)
        return false;
    while (!path.empty())
    {
        const std::size_t slash = path.find('/');
        const std::string_view part = path.substr(0, slash);
        if (part.empty() || part == "." || part == "..")
            return false;
        path = slash == std::string_view::npos ? std::string_view{} : path.substr(slash + 1);
    }
    return true;
}

std::string lowercase(std::string_view text)
{
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return out;
}

std::uint32_t crc_of(const void* data, std::size_t size)
{
    return static_cast<std::uint32_t>(crc32_z(0, static_cast<const Bytef*>(data), size));
}

struct Row
{
    std::string sha256;
    std::uint64_t size{};
    std::string path;
};

bool parse_manifest(std::string_view text, const std::string& version, std::vector<Row>& rows, std::string& body,
    std::string& error)
{
    const auto next_line = [&](std::string_view& line)
    {
        if (text.empty())
            return false;
        const std::size_t end = text.find('\n');
        line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1);
        return true;
    };

    std::string_view line;
    if (!next_line(line) || line != SchemaFull || !next_line(line) || line != "version=" + version)
    {
        error = "the archive's manifest is not the full manifest of " + version;
        return false;
    }
    body = text;
    while (next_line(line))
    {
        if (line.empty())
            continue;
        const std::size_t first = line.find('\t');
        const std::size_t second = first == std::string_view::npos ? first : line.find('\t', first + 1);
        Row row;
        const char* const size = line.data() + 65;
        const char* const sizeEnd = second == std::string_view::npos ? nullptr : line.data() + second;
        if (first != 64 || !sizeEnd || std::from_chars(size, sizeEnd, row.size).ptr != sizeEnd || size == sizeEnd ||
            !safe_path(line.substr(second + 1)))
        {
            error = "the archive's manifest is malformed";
            return false;
        }
        row.sha256 = lowercase(line.substr(0, 64));
        row.path = line.substr(second + 1);
        rows.push_back(std::move(row));
    }
    if (rows.empty() || rows.size() > MaximumFiles)
    {
        error = "the archive's manifest declares an impossible file count";
        return false;
    }
    return true;
}
} // namespace

// A record of the release's archive, as its directory says it.
struct EngineUpdate::Entry
{
    std::string name;
    std::uint64_t header{}; // where its local record starts
    std::uint64_t end{};    // where the record after it starts
    std::uint64_t packed{};
    std::uint64_t size{};
    std::uint32_t crc{};
    std::uint16_t method{};
    std::uint16_t flags{};
    std::uint16_t time{};
    std::uint16_t date{};
};

// Writes the patch archive: a plain ZIP the applier's minizip reads.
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
    const std::uint64_t tailStart = size > TailBytes ? size - TailBytes : 0;
    std::vector<std::uint8_t> tail;
    if (size < 22 || !Take({tailStart, size}, tail, cancel, error))
        return false;

    std::size_t end = tail.size() - 22;
    while (le32(tail.data() + end) != SignatureEnd || end + 22 + le16(tail.data() + end + 20) != tail.size())
    {
        if (!end--)
        {
            error = "the archive has no directory";
            return false;
        }
    }
    std::uint64_t count = le16(tail.data() + end + 10);
    std::uint64_t directorySize = le32(tail.data() + end + 12);
    std::uint64_t directoryOffset = le32(tail.data() + end + 16);
    if (count == 0xffff || directorySize == Mask32 || directoryOffset == Mask32)
    {
        std::vector<std::uint8_t> record;
        const std::uint64_t place = end >= 20 && le32(tail.data() + end - 20) == SignatureLocator64 ?
            le64(tail.data() + end - 12) :
            size;
        if (size < 56 || place > size - 56 || !Take({place, place + 56}, record, cancel, error) ||
            le32(record.data()) != SignatureEnd64)
        {
            if (error.empty())
                error = "the archive's ZIP64 directory is damaged";
            return false;
        }
        count = le64(record.data() + 32);
        directorySize = le64(record.data() + 40);
        directoryOffset = le64(record.data() + 48);
    }
    if (count > MaximumEntries || directorySize > MaximumDirectoryBytes || directoryOffset > size ||
        directorySize > size - directoryOffset)
    {
        error = "the archive directory is out of bounds";
        return false;
    }
    std::vector<std::uint8_t> directory;
    if (!Take({directoryOffset, directoryOffset + directorySize}, directory, cancel, error))
        return false;

    error = "the archive directory is damaged";
    std::vector<Entry> entries;
    std::size_t offset = 0;
    for (std::uint64_t index = 0; index != count; ++index)
    {
        if (directory.size() - offset < 46 || le32(directory.data() + offset) != SignatureCentral)
            return false;
        const std::uint8_t* const record = directory.data() + offset;
        const std::size_t nameLength = le16(record + 28);
        const std::size_t extraEnd = 46 + nameLength + le16(record + 30);
        const std::size_t length = extraEnd + le16(record + 32);
        if (directory.size() - offset < length)
            return false;
        Entry entry;
        entry.flags = le16(record + 8);
        entry.method = le16(record + 10);
        entry.time = le16(record + 12);
        entry.date = le16(record + 14);
        entry.crc = le32(record + 16);
        entry.packed = le32(record + 20);
        entry.size = le32(record + 24);
        entry.header = le32(record + 42);
        entry.name.assign(reinterpret_cast<const char*>(record + 46), nameLength);

        // ZIP64 values replace exactly the fields saturated at 32 bits, in this order.
        for (std::size_t extra = 46 + nameLength; extra + 4 <= extraEnd;)
        {
            const std::size_t fieldsEnd = extra + 4 + le16(record + extra + 2);
            if (fieldsEnd > extraEnd)
                break;
            if (le16(record + extra) == 0x0001)
            {
                std::size_t field = extra + 4;
                for (std::uint64_t* const value : {&entry.size, &entry.packed, &entry.header})
                {
                    if (*value != Mask32 || field + 8 > fieldsEnd)
                        continue;
                    *value = le64(record + field);
                    field += 8;
                }
            }
            extra = fieldsEnd;
        }

        // Encrypted, or packed some way the applier cannot read either.
        if (entry.flags & 1 || (entry.method && entry.method != Z_DEFLATED))
        {
            error = "the archive holds an entry this client cannot read: " + entry.name;
            return false;
        }
        entries.push_back(std::move(entry));
        offset += length;
    }

    // Where each record ends: where the next one starts, or the directory for the last.
    std::ranges::sort(entries, {}, &Entry::header);
    std::unordered_map<std::string, const Entry*> byName;
    for (std::size_t index = 0; index != entries.size(); ++index)
    {
        Entry& entry = entries[index];
        entry.end = index + 1 != entries.size() ? entries[index + 1].header : directoryOffset;
        if (entry.header >= directoryOffset || entry.end - entry.header < LocalHeaderBytes ||
            entry.packed > entry.end - entry.header - LocalHeaderBytes || !byName.emplace(entry.name, &entry).second)
            return false;
        if (entry.name.ends_with('/') && safe_path(std::string_view(entry.name).substr(0, entry.name.size() - 1)))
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
    const std::size_t begin = LocalHeaderBytes + le16(record.data() + 26) + le16(record.data() + 28);
    std::string manifest;
    const auto take = [&](const std::uint8_t* data, std::size_t length)
    {
        manifest.append(reinterpret_cast<const char*>(data), length);
        return manifest.size() <= manifestEntry.size;
    };
    // Nothing else describes the manifest, so its archive CRC is what it is checked by.
    const bool unpacked = le32(record.data()) == SignatureLocal && begin + manifestEntry.packed <= record.size() &&
        (manifestEntry.method ? Inflater().Feed(record.data() + begin, static_cast<std::size_t>(manifestEntry.packed), take) :
                                take(record.data() + begin, static_cast<std::size_t>(manifestEntry.packed)));
    if (!unpacked || manifest.size() != manifestEntry.size || crc_of(manifest.data(), manifest.size()) != manifestEntry.crc)
    {
        error = "the archive's manifest is damaged";
        m_archive->Forget({0, size});
        return false;
    }

    std::vector<Row> rows;
    if (!parse_manifest(manifest, m_release.version, rows, m_rows, error))
        return false;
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
        const std::filesystem::path local = m_root / path_of(row.path);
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
        m_files.Add({.name = row->path, .sha256 = row->sha256, .size = row->size, .local = m_root / path_of(row->path),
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
    if (!m_archive->Read({entry.header, entry.header + LocalHeaderBytes}, header) || le32(header.data()) != SignatureLocal)
        return false;
    const std::uint64_t names = entry.header + LocalHeaderBytes;
    const std::uint64_t begin = names + le16(header.data() + 26) + le16(header.data() + 28);
    std::vector<std::uint8_t> name;
    if (begin + entry.packed > entry.end || !m_archive->Read({names, names + le16(header.data() + 26)}, name) ||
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
