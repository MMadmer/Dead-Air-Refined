// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Cooked.h"

#include "xrCore/LocatorAPI.h"
#include "xrCore/Platform/System.h"

#include <common/xxhash.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <filesystem>
#include <utility>
#include <vector>

namespace Assets
{
namespace
{
static_assert(std::endian::native == std::endian::little, "the parts are written as they lie in memory");

constexpr size_t ALIGNMENT = 64;
// A file: the head, the table of the parts, the parts, each at a multiple of ALIGNMENT.
struct CookedHead
{
    u64 mark;
    u64 key;
    u64 size; // of the whole file
    u64 parts;
    u64 sum; // of what is above and of the table
};
struct CookedPart
{
    u64 at;
    u64 size;
    u64 sum;
};
// Another layout of the file is another mark.
constexpr u64 COOKED_MARK = 0x314B4F4F435A5247; // "GRZCOOK1"

constexpr u64 ROOM = u64{3} << 30;
// How much of a disk's free space the store may take.
constexpr u64 SHARE_OF_FREE = 4;
// The time of a file is renewed no oftener than that: a run that finds a piece writes nothing to the disk for it.
constexpr s64 SECONDS_OF_A_DAY = 24 * 60 * 60;

constexpr u64 aligned(const u64 size) { return (size + ALIGNMENT - 1) & ~u64{ALIGNMENT - 1}; }

u64 hash_of(const void* data, const size_t size, const u64 seed) { return XXH64(data, size, seed); }

u64 sum_of(const CookedHead& head, const CookedPart* table)
{
    return hash_of(table, head.parts * sizeof(CookedPart), hash_of(&head, offsetof(CookedHead, sum), 0));
}

s64 now()
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string name_of(const Recipe& recipe)
{
    string128 name;
    xr_sprintf(name, "%s_%016llx.bin", recipe.kind(), static_cast<unsigned long long>(recipe.key()));
    return name;
}

struct CloseFile
{
    void operator()(std::FILE* file) const { std::fclose(file); }
};
} // namespace

Recipe::Recipe(pcstr kind, const u32 version) : m_kind(kind), m_key(hash_of(kind, xr_strlen(kind), version)) {}

void Recipe::add_bytes(const void* data, const size_t size) { m_key = hash_of(data, size, m_key); }

bool Recipe::add_file(pcstr path)
{
    enum class Known : u32
    {
        Nothing,
        Archived,
        Read,
    };
    const CLocatorAPI::file* const file = FS.GetFileDesc(path);
    if (file && file->crc) // (a loose file has none)
    {
        add(Known::Archived);
        add(file->crc);
        add(file->size_real);
        add(file->size_compressed);
        return true;
    }
    IReader* reader = FS.r_open(path);
    if (!reader)
    {
        add(Known::Nothing);
        return false;
    }
    add(Known::Read);
    add_bytes(reader->pointer(), reader->length());
    FS.r_close(reader);
    return true;
}

Platform::Bytes Cooked::part(const size_t index) const
{
    if (index >= m_count)
        return {};
    const u8* const file = m_lines[0].bytes;
    const CookedPart& part = reinterpret_cast<const CookedPart*>(file + sizeof(CookedHead))[index];
    return {file + part.at, static_cast<size_t>(part.size)};
}

CookedStore::CookedStore(std::string folder, const u64 room) : m_folder(std::move(folder)), m_room(room) {}

void CookedStore::read_folder()
{
    if (std::exchange(m_known, true))
        return;
    for (const Platform::FolderEntry& entry : Platform::folder_entries(m_folder.c_str()))
    {
        // (Anything else is what a run that was cut off left of a piece it was writing.)
        if (entry.folder || !entry.name.ends_with(".bin"))
        {
            if (!entry.folder)
                Platform::remove_file(path_of(entry.name).c_str());
            continue;
        }
        m_pieces.emplace(entry.name, Piece{entry.size, entry.modified, 0, false});
        m_bytes += entry.size;
    }
    std::error_code error;
    const std::filesystem::path here = Platform::native_path(m_folder.c_str());
    std::filesystem::space_info disk = std::filesystem::space(here, error);
    if (error) // the folder is not there yet
        disk = std::filesystem::space(here.root_path(), error);
    if (!error)
        m_room = std::min(m_room, (disk.available + m_bytes) / SHARE_OF_FREE);
    Msg("* [cooked] %zu pieces, %.1f MB of %.0f MB", m_pieces.size(), double(m_bytes) / (1 << 20), double(m_room) / (1 << 20));
}

void CookedStore::use(Piece& piece)
{
    if (!piece.turn)
        m_in_use += piece.size;
    piece.turn = ++m_turn;
}

void CookedStore::forget(const Pieces::iterator piece)
{
    m_bytes -= piece->second.size;
    if (piece->second.turn)
        m_in_use -= piece->second.size;
    m_pieces.erase(piece);
}

void CookedStore::make_room()
{
    if (m_bytes <= m_room)
        return;
    std::vector<Pieces::iterator> oldest;
    oldest.reserve(m_pieces.size());
    for (auto it = m_pieces.begin(); it != m_pieces.end(); ++it)
        if (!it->second.turn)
            oldest.push_back(it);
    std::ranges::sort(oldest, {}, [](const Pieces::iterator it) { return it->second.used; });
    // More than is needed goes at once: the next pieces find their place without another look.
    const u64 wanted = m_room - m_room / 8;
    for (const Pieces::iterator it : oldest)
    {
        if (m_bytes <= wanted)
            return;
        // (One that another program holds stays for the next time.)
        const std::string path = path_of(it->first);
        if (!Platform::remove_file(path.c_str()) && Platform::file_info(path.c_str()))
            continue;
        ++m_removed;
        forget(it);
    }
}

Cooked CookedStore::read(pcstr path, const u64 key)
{
    const std::unique_ptr<std::FILE, CloseFile> file(Platform::open_file(path, "rb"));
    const u64 size = file ? Platform::file_size(file.get()).value_or(0) : 0;
    if (size < sizeof(CookedHead))
        return {};
    Cooked piece;
    piece.m_lines = std::make_unique_for_overwrite<Cooked::Line[]>(aligned(size) / ALIGNMENT);
    u8* const bytes = piece.m_lines[0].bytes;
    std::setvbuf(file.get(), nullptr, _IONBF, 0);
    if (std::fread(bytes, 1, size, file.get()) != size)
        return {};

    const CookedHead& head = *reinterpret_cast<const CookedHead*>(bytes);
    if (head.mark != COOKED_MARK || head.key != key || head.size != size || !head.parts || head.parts > MOST_PARTS ||
        size < sizeof(CookedHead) + head.parts * sizeof(CookedPart))
        return {};
    const CookedPart* const table = reinterpret_cast<const CookedPart*>(bytes + sizeof(CookedHead));
    if (head.sum != sum_of(head, table))
        return {};
    for (const CookedPart& part : std::span(table, head.parts))
        if (part.at > size || part.size > size - part.at || part.at % ALIGNMENT || hash_of(bytes + part.at, part.size, 0) != part.sum)
            return {};
    piece.m_count = head.parts;
    return piece;
}

Cooked CookedStore::find(const Recipe& recipe)
{
    const std::string name = name_of(recipe);
    u64 turn;
    {
        const std::lock_guard guard(m_lock);
        read_folder();
        const auto known = m_pieces.find(name);
        if (known == m_pieces.end())
            return {};
        use(known->second);
        turn = known->second.turn;
    }
    const std::string path = path_of(name);
    Cooked piece = read(path.c_str(), recipe.key());

    const std::lock_guard guard(m_lock);
    const auto known = m_pieces.find(name);
    if (!piece)
    {
        // (Unless another has asked for it or made it again meanwhile.)
        if (known != m_pieces.end() && known->second.turn == turn)
        {
            Msg("~ [cooked] '%s' is cut off or spoilt: it is made again", name.c_str());
            ++m_spoilt;
            Platform::remove_file(path.c_str());
            forget(known);
        }
        return {};
    }
    ++m_found;
    if (const s64 time = now(); known != m_pieces.end() && std::abs(time - known->second.used) > SECONDS_OF_A_DAY)
    {
        known->second.used = time;
        (void)Platform::set_modified(path.c_str(), time);
    }
    return piece;
}

void CookedStore::keep(const Recipe& recipe, const std::span<const Platform::Bytes> parts)
{
    R_ASSERT(!parts.empty() && parts.size() <= MOST_PARTS);
    std::array<CookedPart, MOST_PARTS> table;
    CookedHead head{.mark = COOKED_MARK, .key = recipe.key(), .size = 0, .parts = parts.size(), .sum = 0};
    static constexpr u8 nothing[ALIGNMENT]{};
    std::vector<Platform::Bytes> written;
    written.reserve(2 + parts.size() * 2);
    written.push_back(Platform::bytes_of(&head, sizeof(head)));
    written.push_back(Platform::bytes_of(table.data(), parts.size() * sizeof(CookedPart)));
    head.size = sizeof(head) + parts.size() * sizeof(CookedPart);
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const u64 at = aligned(head.size);
        table[i] = {.at = at, .size = parts[i].size(), .sum = 0};
        written.push_back(Platform::bytes_of(nothing, at - head.size));
        written.push_back(parts[i]);
        head.size = at + parts[i].size();
    }

    const std::string name = name_of(recipe);
    {
        const std::lock_guard guard(m_lock);
        read_folder();
        const auto known = m_pieces.find(name);
        const bool made = known != m_pieces.end() && known->second.made;
        if (m_refused || m_in_use + head.size > m_room || made || !m_being_written.insert(name).second)
            return;
        if (known != m_pieces.end())
            forget(known);
        m_in_use += head.size;
    }

    for (size_t i = 0; i < parts.size(); ++i)
        table[i].sum = hash_of(parts[i].data(), parts[i].size(), 0);
    head.sum = sum_of(head, table.data());

    const std::string path = path_of(name);
    const std::error_code error = Platform::replace_file(path.c_str(), written, false);

    const std::lock_guard guard(m_lock);
    m_being_written.erase(name);
    if (error)
    {
        m_in_use -= head.size;
        if (!std::exchange(m_refused, true))
            Msg("! [cooked] '%s' is not written, and nothing more is in this run: %s", path.c_str(),
                Platform::error_text(error.value()).c_str());
        return;
    }
    ++m_made;
    m_bytes += head.size;
    m_pieces.insert_or_assign(name, Piece{head.size, now(), ++m_turn, true});
    make_room();
}

CookedStore::Figures CookedStore::figures()
{
    const std::lock_guard guard(m_lock);
    return {.pieces = m_pieces.size(), .bytes = m_bytes, .room = m_room, .found = m_found, .made = m_made, .spoilt = m_spoilt,
        .removed = m_removed};
}

CookedStore& cooked()
{
    static CookedStore store = []
    {
        string_path folder;
        FS.update_path(folder, "$app_data_root$", "cache" DELIMITER "cooked" DELIMITER);
        return CookedStore(folder, ROOM);
    }();
    return store;
}
} // namespace Assets
