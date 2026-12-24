// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundCatalog.h"
#include "SoundFile.h"

#include "xrCore/Threading/ScopeLock.hpp"

#include <bit>
#include <charconv>
#include <type_traits>

namespace
{
// FNV-1a: written to the disk, so it is one that never changes.
u64 hash_of(std::string_view text)
{
    u64 hash = 14695981039346656037ull;
    for (const char c : text)
        hash = (hash ^ u8(c)) * 1099511628211ull;
    return hash;
}

// The comment of the game starts with its version and holds every field of that version. A shorter one is an
// encoder's own tag.
void read_comment(std::span<const u8> comment, SoundHeader& header)
{
    const auto field = [comment](size_t index) {
        u32 value;
        std::memcpy(&value, comment.data() + index * sizeof(value), sizeof(value));
        return value;
    };
    const auto number = [&field](size_t index) { return std::bit_cast<float>(field(index)); };

    const size_t fields = comment.size() / sizeof(u32);
    const u32 version = fields ? field(0) : 0;
    constexpr size_t needed[] = { 0, 4, 5, 6 };
    if (!version || version >= std::size(needed) || fields < needed[version])
        return;

    header.stated = 1;
    header.min_distance = number(1);
    header.max_distance = number(2);
    header.base_volume = version == 1 ? 1.f : number(3);
    header.game_type = field(version == 1 ? 3 : 4);
    header.max_ai_distance = version == 3 ? number(5) : header.max_distance;
    header.recorded_min = header.min_distance;
    header.recorded_max = header.max_distance;
    header.recorded_volume = header.base_volume;
}

// Who writes a description's values into the file names in another comment what stood there before: the least and the
// greatest distance and the volume, or nothing.
void read_recorded(pcstr text, SoundHeader& header)
{
    if (!text)
        return;
    const char* end = text + xr_strlen(text);
    for (float* value : { &header.recorded_min, &header.recorded_max, &header.recorded_volume })
    {
        *value = NAN;
        while (text != end && *text == ' ')
            ++text;
        text = std::from_chars(text, end, *value).ptr;
    }
}

// The file system knows its files by their names in lower case.
const CLocatorAPI::file* file_of(pcstr name, string_path& path)
{
    xr_strcpy(path, name);
    return FS.GetFileDesc(xr_strlwr(path));
}
} // namespace

bool SoundCatalog::describe(pcstr file, SoundHeader& header, std::optional<SoundFindings>* findings)
{
    string_path path;
    const CLocatorAPI::file* found = file_of(file, path);
    if (!found)
        return false;

    Entry entry{ hash_of(found->name), found->crc, found->size_real, found->modif };
    {
        ScopeLock lock(&m_lock);
        const auto it = m_entries.find(entry.name);
        if (it != m_entries.end() && it->second.checksum == entry.checksum && it->second.size == entry.size &&
            it->second.time == entry.time)
        {
            header = it->second.header;
            if (findings && it->second.examined)
                *findings = it->second.findings;
            return true;
        }
    }

    SoundFile sound;
    if (!sound.open(path))
        return false;
    entry.header.rate = sound.rate();
    entry.header.channels = sound.channels();
    entry.header.frames = sound.frames();
    read_comment(sound.comment(), entry.header);
    read_recorded(sound.comment("RECORDED"), entry.header);
    header = entry.header;

    ScopeLock lock(&m_lock);
    m_entries.insert_or_assign(entry.name, entry);
    ++m_unsaved;
    return true;
}

void SoundCatalog::learn(pcstr file, const SoundFindings& findings)
{
    string_path path;
    const CLocatorAPI::file* found = file_of(file, path);
    if (!found)
        return;
    ScopeLock lock(&m_lock);
    const auto it = m_entries.find(hash_of(found->name));
    if (it == m_entries.end())
        return;
    it->second.findings = findings;
    it->second.examined = 1;
    ++m_unsaved;
}

void SoundCatalog::open(pcstr path)
{
    static_assert(std::is_trivially_copyable_v<Entry> && sizeof(Entry) == 96);

    // The file system knows its files by their names in lower case.
    string_path name;
    xr_strcpy(name, path);
    m_path = xr_strlwr(name);
    IReader* reader = FS.r_open(name);
    if (!reader)
        return;
    const size_t head = 3 * sizeof(u32);
    if (size_t(reader->length()) > head && reader->r_u32() == MAGIC && reader->r_u32() == VERSION)
    {
        const u32 sum = reader->r_u32();
        const size_t size = reader->length() - head;
        const void* data = reader->pointer();
        if (!(size % sizeof(Entry)) && crc32(data, u32(size)) == sum)
        {
            m_entries.reserve(size / sizeof(Entry));
            Entry entry;
            for (size_t at = 0; at < size; at += sizeof(Entry))
            {
                std::memcpy(&entry, static_cast<const u8*>(data) + at, sizeof(Entry));
                m_entries.emplace(entry.name, entry);
            }
        }
    }
    FS.r_close(reader);
}

void SoundCatalog::save()
{
    xr_vector<Entry> entries;
    {
        ScopeLock lock(&m_lock);
        entries.reserve(m_entries.size());
        for (const auto& [name, entry] : m_entries)
            entries.push_back(entry);
        m_unsaved = 0;
    }
    const u32 size = u32(entries.size() * sizeof(Entry));
    CMemoryWriter writer;
    writer.w_u32(MAGIC);
    writer.w_u32(VERSION);
    writer.w_u32(crc32(entries.data(), size));
    writer.w(entries.data(), size);

    const xr_string temporary = m_path + ".tmp";
    if (writer.save_to(temporary.c_str()))
        FS.file_rename(temporary.c_str(), m_path.c_str(), true);
}

void SoundCatalog::update(double now)
{
    if (m_path.empty() || m_saving.busy())
        return;
    u32 unsaved;
    {
        ScopeLock lock(&m_lock);
        unsaved = m_unsaved;
    }
    if (unsaved != m_seen_unsaved)
    {
        m_seen_unsaved = unsaved;
        m_save_at = now + QUIET;
        return;
    }
    if (!unsaved || now < m_save_at)
        return;
    m_saving.start(JobPriority::Normal, "sound: catalog", [this] { save(); });
}

void SoundCatalog::close()
{
    m_saving.wait();
    if (!m_path.empty() && m_unsaved)
        save();
    m_entries.clear();
    m_path.clear();
}
