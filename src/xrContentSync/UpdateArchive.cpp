// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "UpdateArchive.h"

#include "Inflater.h"
#include "LittleEndian.h"
#include "Platform/Files.h"
#include "xrNet/Text.h"

#include <algorithm>
#include <unordered_set>

namespace UpdateArchive
{
namespace
{
using LittleEndian::ReadU16;
using LittleEndian::ReadU32;
using LittleEndian::ReadU64;

constexpr std::uint32_t SignatureEnd64 = 0x06064b50;
constexpr std::uint32_t SignatureLocator64 = 0x07064b50;
constexpr std::uint64_t Mask32 = 0xffffffffull;

// The end of an archive that carries no comment, with the directory of a few hundred files.
constexpr std::uint64_t TailBytes = 16 * 1024;
// An archive of a thousand files has a directory of about a hundred kilobytes; anything far past
// that is not an update archive.
constexpr std::uint64_t MaximumDirectoryBytes = 8 * 1024 * 1024;
constexpr std::uint64_t MaximumEntries = 4096;

constexpr std::string_view SchemaFull = "schema=dead-air-refined.update/1";
constexpr std::string_view SchemaPatch = "schema=dead-air-refined.update/2";

// MAJOR.MINOR.PATCH.
bool plain_version(std::string_view text)
{
    for (int part = 0; part != 3; ++part)
    {
        const std::size_t digits = std::min(text.find_first_not_of("0123456789"), text.size());
        if (!digits || (part != 2 && (digits == text.size() || text[digits] != '.')))
            return false;
        text.remove_prefix(part == 2 ? digits : digits + 1);
    }
    return text.empty();
}

bool write_entry(const ContentFiles::Mapping& archive, const Entry& entry, const std::filesystem::path& target)
{
    const std::uint8_t* const record = archive.Data() + entry.header;
    const std::uint64_t begin = DataStart(record);
    if (ReadU32(record) != SignatureLocal || begin + entry.packed > entry.end - entry.header)
        return false;
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    ContentFiles::File file(target, ContentFiles::File::Open::Create);
    std::uint64_t written = 0;
    bool program = false;
    const auto put = [&](const std::uint8_t* data, std::size_t size)
    {
        if (!written)
            program = std::string_view(reinterpret_cast<const char*>(data), size).starts_with("\x7f" "ELF");
        written += size;
        return written <= entry.size && file.Write(data, size);
    };
    const std::size_t packed = static_cast<std::size_t>(entry.packed);
    const bool whole = file && (entry.method ? Inflater().Feed(record + begin, packed, put) : put(record + begin, packed)) &&
        written == entry.size && file.Flush();
    file.Close();
    // Linux starts no file that is not marked as a program, and the archive says nothing of it.
    if (program)
        std::filesystem::permissions(target, std::filesystem::perms::owner_exec | std::filesystem::perms::group_exec |
            std::filesystem::perms::others_exec, std::filesystem::perm_options::add, error);
    return whole && !error;
}
} // namespace

bool SafePath(std::string_view path)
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

std::filesystem::path PathOf(std::string_view utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

std::string NameOf(const std::filesystem::path& path)
{
    const std::u8string name = path.generic_u8string();
    return {name.begin(), name.end()};
}

std::uint64_t DataStart(const std::uint8_t* const localHeader)
{
    return LocalHeaderBytes + ReadU16(localHeader + 26) + ReadU16(localHeader + 28);
}

bool ReadDirectory(const std::uint64_t size, const Take& take, std::vector<Entry>& entries, std::string& error)
{
    const std::uint64_t tailStart = size > TailBytes ? size - TailBytes : 0;
    std::vector<std::uint8_t> tail;
    if (size < 22)
    {
        error = "the archive has no directory";
        return false;
    }
    if (!take({tailStart, size}, tail, error))
        return false;

    std::size_t end = tail.size() - 22;
    while (ReadU32(tail.data() + end) != SignatureEnd || end + 22 + ReadU16(tail.data() + end + 20) != tail.size())
    {
        if (!end--)
        {
            error = "the archive has no directory";
            return false;
        }
    }
    std::uint64_t count = ReadU16(tail.data() + end + 10);
    std::uint64_t directorySize = ReadU32(tail.data() + end + 12);
    std::uint64_t directoryOffset = ReadU32(tail.data() + end + 16);
    if (count == 0xffff || directorySize == Mask32 || directoryOffset == Mask32)
    {
        std::vector<std::uint8_t> record;
        const std::uint64_t place = end >= 20 && ReadU32(tail.data() + end - 20) == SignatureLocator64 ?
            ReadU64(tail.data() + end - 12) :
            size;
        if (size < 56 || place > size - 56 || !take({place, place + 56}, record, error) || ReadU32(record.data()) != SignatureEnd64)
        {
            if (error.empty())
                error = "the archive's ZIP64 directory is damaged";
            return false;
        }
        count = ReadU64(record.data() + 32);
        directorySize = ReadU64(record.data() + 40);
        directoryOffset = ReadU64(record.data() + 48);
    }
    if (count > MaximumEntries || directorySize > MaximumDirectoryBytes || directoryOffset > size ||
        directorySize > size - directoryOffset)
    {
        error = "the archive directory is out of bounds";
        return false;
    }
    std::vector<std::uint8_t> directory;
    if (!take({directoryOffset, directoryOffset + directorySize}, directory, error))
        return false;

    error = "the archive directory is damaged";
    entries.clear();
    std::size_t offset = 0;
    for (std::uint64_t index = 0; index != count; ++index)
    {
        if (directory.size() - offset < 46 || ReadU32(directory.data() + offset) != SignatureCentral)
            return false;
        const std::uint8_t* const record = directory.data() + offset;
        const std::size_t nameLength = ReadU16(record + 28);
        const std::size_t extraEnd = 46 + nameLength + ReadU16(record + 30);
        const std::size_t length = extraEnd + ReadU16(record + 32);
        if (directory.size() - offset < length)
            return false;
        Entry entry;
        entry.flags = ReadU16(record + 8);
        entry.method = ReadU16(record + 10);
        entry.time = ReadU16(record + 12);
        entry.date = ReadU16(record + 14);
        entry.crc = ReadU32(record + 16);
        entry.packed = ReadU32(record + 20);
        entry.size = ReadU32(record + 24);
        entry.header = ReadU32(record + 42);
        entry.name.assign(reinterpret_cast<const char*>(record + 46), nameLength);

        // ZIP64 values replace exactly the fields saturated at 32 bits, in this order.
        for (std::size_t extra = 46 + nameLength; extra + 4 <= extraEnd;)
        {
            const std::size_t fieldsEnd = extra + 4 + ReadU16(record + extra + 2);
            if (fieldsEnd > extraEnd)
                break;
            if (ReadU16(record + extra) == 0x0001)
            {
                std::size_t field = extra + 4;
                for (std::uint64_t* const value : {&entry.size, &entry.packed, &entry.header})
                {
                    if (*value != Mask32 || field + 8 > fieldsEnd)
                        continue;
                    *value = ReadU64(record + field);
                    field += 8;
                }
            }
            extra = fieldsEnd;
        }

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
    std::unordered_set<std::string_view> names;
    for (std::size_t index = 0; index != entries.size(); ++index)
    {
        Entry& entry = entries[index];
        entry.end = index + 1 != entries.size() ? entries[index + 1].header : directoryOffset;
        if (entry.header >= directoryOffset || entry.end - entry.header < LocalHeaderBytes ||
            entry.packed > entry.end - entry.header - LocalHeaderBytes || !names.insert(entry.name).second)
            return false;
    }
    error.clear();
    return true;
}

bool ParseManifest(std::string_view text, Manifest& manifest, std::string& error)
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
    // The value of a line of the head, which names a version.
    const auto version_of = [&](std::string_view name, std::string& version)
    {
        std::string_view line;
        if (!next_line(line) || !line.starts_with(name) || !plain_version(line.substr(name.size())))
            return false;
        version = line.substr(name.size());
        return true;
    };

    manifest = {};
    error = "the archive's manifest is malformed";
    std::string_view line;
    if (!next_line(line) || (line != SchemaFull && line != SchemaPatch) || !version_of("version=", manifest.version))
        return false;
    if (line == SchemaPatch &&
        (!next_line(line) || line != "kind=patch" || !version_of("base=", manifest.base) || manifest.base == manifest.version))
        return false;

    manifest.rows = text;
    std::unordered_set<std::string> names;
    std::uint64_t bytes = 0;
    while (next_line(line))
    {
        if (line.empty())
            continue;
        const std::size_t second = line.size() > 65 && line[64] == '\t' ? line.find('\t', 65) : std::string_view::npos;
        Row row;
        if (second == std::string_view::npos || line.substr(0, 64).find_first_not_of("0123456789abcdefABCDEF") != std::string_view::npos ||
            !Net::ReadNumber(line.substr(65, second - 65), row.size) || !SafePath(line.substr(second + 1)))
            return false;
        row.sha256 = Net::Lowered(line.substr(0, 64));
        row.path = line.substr(second + 1);
        if (row.size > MaximumExpandedBytes - bytes || !names.insert(ContentFiles::Key(row.path)).second)
            return false;
        bytes += row.size;
        manifest.files.push_back(std::move(row));
    }
    if (manifest.files.empty() || manifest.files.size() > MaximumFiles)
    {
        error = "the archive's manifest declares an impossible file count";
        return false;
    }
    error.clear();
    return true;
}

bool Unpack(const std::filesystem::path& archive, const std::filesystem::path& folder, std::set<std::string>& files, std::string& error)
{
    const ContentFiles::Mapping mapped(archive);
    std::vector<Entry> entries;
    const Take take = [&](ByteRange range, std::vector<std::uint8_t>& bytes, std::string&)
    {
        bytes.assign(mapped.Data() + range.begin, mapped.Data() + range.end);
        return true;
    };
    if (!ReadDirectory(mapped ? mapped.Size() : 0, take, entries, error))
        return false;

    std::uint64_t bytes = 0;
    for (const Entry& entry : entries)
    {
        const std::string_view name = std::string_view(entry.name).substr(0, entry.name.size() - entry.Folder());
        error = "the archive cannot be unpacked: " + entry.name;
        if (!SafePath(name) || entry.size > MaximumExpandedBytes - bytes)
            return false;
        bytes += entry.size;
        std::error_code failed;
        if (entry.Folder())
            std::filesystem::create_directories(folder / PathOf(name), failed);
        if (failed || (!entry.Folder() && (!files.insert(ContentFiles::Key(name)).second || !write_entry(mapped, entry, folder / PathOf(name)))))
            return false;
    }
    error.clear();
    return true;
}
} // namespace UpdateArchive
