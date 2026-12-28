// LocatorAPI.cpp: implementation of the CLocatorAPI class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop // huh?


#include "FileIndex.h"
#include "FS_internal.h"
#include "Hitches.h"
#include "Crypto/trivial_encryptor.h"
#include "DiskFiles.h"
#include "Debug/CrashReport.h"
#include "Platform/System.h"
#include "Threading/TaskManager.hpp"

#include <ctime>
#include <deque>
#include <mutex>
#include <ranges>

constexpr size_t VFS_STANDARD_FILE = CLocatorAPI::ON_DISK;

#include "xrCore/XMS/xms_core.h"
#include "xrCore/Content/ContentPin.h"
constexpr u32 VFS_INDEX_CACHE_MAGIC = 0x31494656;
constexpr u32 VFS_INDEX_CACHE_VERSION = 6; // after it the archive's full path, in this version and any later
constexpr u32 MAX_VFS_INDEX_ENTRIES = 2'000'000;

namespace
{
// The sizes of files are kept in 32 bits: what is longer reads as the longest there is.
u32 size_kept(u64 size) { return static_cast<u32>(std::min<u64>(size, std::numeric_limits<u32>::max())); }

struct VfsIndexEntry
{
    std::string_view name; // into the archive's index or its cache, terminated
    u32 crc{};
    u32 ptr{};
    u32 sizeReal{};
    u32 sizeCompressed{};
};

bool GetArchiveChunkSignature(const CLocatorAPI::archive& archive, u32 chunkId, u32& chunkSize, u32& chunkCrc)
{
    size_t position = 0;
    while (archive.size - position >= sizeof(u32) * 2)
    {
        u32 type;
        u32 size;
        std::memcpy(&type, archive.file.data() + position, sizeof(type));
        std::memcpy(&size, archive.file.data() + position + sizeof(type), sizeof(size));
        position += sizeof(u32) * 2;
        if (size > archive.size - position)
            return false;
        if ((type & ~CFS_CompressMark) == chunkId)
        {
            chunkSize = size;
            chunkCrc = crc32(archive.file.data() + position, size);
            return true;
        }
        position += size;
    }
    return false;
}

bool ReadVfsIndexString(IReader& reader, std::string_view& value)
{
    if (reader.eof())
        return false;

    const char* text = static_cast<const char*>(reader.pointer());
    const void* terminator = std::memchr(text, 0, reader.elapsed());
    if (!terminator)
        return false;
    value = { text, size_t(static_cast<const char*>(terminator) - text) };
    if (value.size() >= sizeof(string_path))
        return false;

    reader.advance(value.size() + 1);
    return true;
}

std::string full_path(const CLocatorAPI::archive& archive) { return Platform::full_path(archive.path.c_str()); }

// The entries' names are read in place: `reader` stays open for as long as they are used.
bool LoadVfsIndexCache(pcstr cachePath, const CLocatorAPI::archive& archive, u32 chunkSize, u32 chunkCrc,
    IReader*& reader, xr_vector<VfsIndexEntry>& entries)
{
    // Asked of the disk: the file may have been deleted since the folder was listed (delete_orphan_indices).
    reader = Platform::file_info(DiskName(cachePath)) ? FS.r_open(cachePath) : nullptr;
    if (!reader)
        return false;

    bool valid = reader->elapsed() >= static_cast<intptr_t>(sizeof(u32) * 6 + sizeof(u64));
    u32 count = 0;
    if (valid)
    {
        valid = reader->r_u32() == VFS_INDEX_CACHE_MAGIC;
        valid = valid && reader->r_u32() == VFS_INDEX_CACHE_VERSION;
        std::string_view path;
        valid = valid && ReadVfsIndexString(*reader, path) && path == full_path(archive);
        valid = valid && reader->elapsed() >= static_cast<intptr_t>(sizeof(u32) * 4 + sizeof(u64));
        valid = valid && reader->r_u64() == archive.size;
        valid = valid && reader->r_u32() == archive.modif;
        valid = valid && reader->r_u32() == chunkSize;
        valid = valid && reader->r_u32() == chunkCrc;
        count = valid ? reader->r_u32() : 0;
        valid = valid && count <= MAX_VFS_INDEX_ENTRIES;
    }

    if (valid)
        entries.reserve(count);
    for (u32 i = 0; valid && i < count; ++i)
    {
        VfsIndexEntry entry;
        valid = ReadVfsIndexString(*reader, entry.name);
        valid = valid && reader->elapsed() >= static_cast<intptr_t>(sizeof(u32) * 4);
        if (valid)
        {
            entry.crc = reader->r_u32();
            entry.ptr = reader->r_u32();
            entry.sizeReal = reader->r_u32();
            entry.sizeCompressed = reader->r_u32();
            valid = entry.ptr <= archive.size && entry.sizeCompressed <= archive.size - entry.ptr;
        }
        if (valid)
            entries.push_back(entry);
    }
    valid = valid && reader->eof();

    if (!valid)
    {
        entries.clear();
        FS.r_close(reader);
    }
    return valid;
}

void SaveVfsIndexCache(pcstr cachePath, const CLocatorAPI::archive& archive, u32 chunkSize, u32 chunkCrc,
    const xr_vector<VfsIndexEntry>& entries)
{
    CMemoryWriter writer;
    writer.w_u32(VFS_INDEX_CACHE_MAGIC);
    writer.w_u32(VFS_INDEX_CACHE_VERSION);
    writer.w_stringZ(full_path(archive).c_str());
    writer.w_u64(archive.size);
    writer.w_u32(archive.modif);
    writer.w_u32(chunkSize);
    writer.w_u32(chunkCrc);
    writer.w_u32(static_cast<u32>(entries.size()));
    for (const VfsIndexEntry& entry : entries)
    {
        writer.w_stringZ(entry.name.data());
        writer.w_u32(entry.crc);
        writer.w_u32(entry.ptr);
        writer.w_u32(entry.sizeReal);
        writer.w_u32(entry.sizeCompressed);
    }

    FS.replace_file(cachePath, writer.pointer(), writer.size(), false);
}

// A chunk of the archive itself; null when it holds none of this id.
IReader* OpenArchiveChunk(const CLocatorAPI::archive& archive, u32 id, bool encrypted)
{
    IReader file(const_cast<u8*>(archive.file.data()), archive.size);
    bool compressed = false;
    const size_t size = file.find_chunk(id, &compressed);
    if (!size)
        return nullptr;
    if (!compressed)
        return xr_new<IReader>(file.pointer(), size);

    u8* unpacked = nullptr;
    size_t unpackedSize = 0;
    const auto unpack = [&](void* bytes) { return _decompressLZ(&unpacked, &unpackedSize, bytes, size, archive.size); };
    const auto decrypt = [&](trivial_encryptor::key_flag key)
    {
        xr_vector<u8> plain(size);
        g_trivial_encryptor.decode(file.pointer(), static_cast<u32>(size), plain.data(), key);
        return unpack(plain.data());
    };
    const bool whole = encrypted ?
        decrypt(trivial_encryptor::key_flag::worldwide) || decrypt(trivial_encryptor::key_flag::russian) :
        unpack(file.pointer());
    R_ASSERT3(whole, "Can't decompress archive", archive.path.c_str());
    return xr_new<CTempReader>(unpacked, unpackedSize, 0);
}
}

xr_unique_ptr<CLocatorAPI> xr_FS;

static constexpr pcstr FSLTX = "fsgame.ltx";

CLocatorAPI::CLocatorAPI() : m_files(xr_make_unique<FileIndex>())
{
    m_Flags.zero();
    m_iLockRescan = 0;
    dwOpenCounter = 0;
}

CLocatorAPI::~CLocatorAPI()
{
    VERIFY(0 == m_iLockRescan);
}

const CLocatorAPI::file* CLocatorAPI::RegisterExternal(pcstr name)
{
    const auto info = Platform::file_info(DiskName(name));
    if (!info)
        return nullptr;
    const u32 size = size_kept(info->size);
    return Register(name, VFS_STANDARD_FILE, 0, 0, size, size, u32(info->modified));
}

const CLocatorAPI::file* CLocatorAPI::Register(
    pcstr name, size_t vfs, u32 crc, u32 ptr, u32 size_real, u32 size_compressed, u32 modif)
{
    // A full path, as long as the folders around it: a root of any depth the system takes.
    string_path temp_file_name;
    xr_strcpy(temp_file_name, sizeof temp_file_name, name);
    xr_strlwr(temp_file_name);

    // Register file
    file desc;
    desc.name = temp_file_name;
    desc.vfs = vfs;
    desc.crc = crc;
    desc.ptr = ptr;
    desc.size_real = size_real;
    desc.size_compressed = size_compressed;
    desc.modif = modif & ~u32(0x3);
    desc.order = ++m_registered;
    // Msg("registering file %s - %d", name, size_real);
    // if file already exist - update info
    if (const file* known = m_files->find(temp_file_name))
        cover(*known, desc);
    bool added = false;
    const file* registered = m_files->add(desc, added);
    if (!added)
        return registered;
    m_files_added.fetch_add(1, std::memory_order_relaxed);

    // Try to register folder(s)
    string_path temp;
    xr_strcpy(temp, sizeof temp, registered->name);
    string_path path;
    string_path folder;
    while (temp[0])
    {
        xr_split_folder(temp, path, folder);
        xr_strcat(path, folder);
        // (Above the root there is nothing: no file is known by an empty name.)
        if (path[0] && !exist(path))
        {
            desc.name = path;
            desc.vfs = VFS_STANDARD_FILE;
            desc.ptr = 0;
            desc.size_real = 0;
            desc.size_compressed = 0;
            desc.modif = u32(-1);
            m_files->add(desc, added);
        }
        xr_strcpy(temp, sizeof temp, folder);
        if (xr_strlen(temp))
            temp[xr_strlen(temp) - 1] = 0;
    }
    return registered;
}

namespace
{
// The files a mod's version of which has to be known although another one stands over it: ours may give way to it. The
// settings of the game tell which mod is a game of its own.
bool of_interest(std::string_view name)
{
    return (name.ends_with(".xml") && name.contains(DELIMITER "configs" DELIMITER "ui" DELIMITER)) ||
        (name.ends_with(".script") && name.contains(DELIMITER "scripts" DELIMITER)) ||
        name.ends_with(DELIMITER "configs" DELIMITER "system.ltx");
}
} // namespace

void CLocatorAPI::cover(const file& replaced, const file& by)
{
    if (!replaced.order || !of_interest(replaced.name))
        return;
    // A folder read once more names the same file of the disk.
    if (replaced.vfs == by.vfs)
        return;
    const std::scoped_lock lock(m_covered_lock);
    m_covered[replaced.name].push_back(replaced);
}

xr_vector<CLocatorAPI::file> CLocatorAPI::versions(pcstr full_name) const
{
    string_path name;
    xr_strcpy(name, full_name);
    xr_strlwr(name);
    xr_vector<file> found;
    if (!of_interest(name))
        return found;
    const file* last = m_files->find(name);
    if (!last)
        return found;
    {
        const std::scoped_lock lock(m_covered_lock);
        if (const auto it = m_covered.find(name); it != m_covered.end())
            found = it->second;
    }
    found.push_back(*last);
    return found;
}

std::string_view CLocatorAPI::set_of(const file& version) const
{
    if (version.vfs == VFS_STANDARD_FILE)
        return {};
    std::string_view name = m_archives[version.vfs].path.c_str();
    name = name.substr(name.find_last_of("\\/") + 1);
    return name.substr(0, name.find('.'));
}

CLocatorAPI::Source CLocatorAPI::source_of(const file& version) const
{
    const std::string_view set = set_of(version);
    if (set.empty())
        return Source::Disk;
    if (set.starts_with("xtra_dead_air_x64"))
        return Source::Port;
    constexpr std::string_view game[] = { "configs", "levels", "meshes", "movie", "sounds", "textures", "xtra" };
    return std::ranges::contains(game, set) ? Source::Game : Source::Mod;
}

IReader* CLocatorAPI::r_open(const file& version)
{
    return version.vfs == VFS_STANDARD_FILE ? file_from_disk(place_of(version).on_disk, version) : file_from_archive(version.name, version);
}

void CLocatorAPI::LoadArchive(archive& A, pcstr entrypoint)
{
    // Create base path
    xr_string fs_entry_point;
    if (FS_Path* root = nullptr; get_path("$fs_root$", &root))
        fs_entry_point = root->m_Path;

    bool shouldDecrypt = false;
    pcstr folder = "gamedata" DELIMITER;
    if (A.header)
    {
        const pcstr place = A.header->r_string("header", "entry_point");
        if (place && xr_stricmp(place, "gamedata"))
        {
            // Whatever the alias is, the folder after it is one of the game's.
            R_ASSERT2(*place == '$', place);
            const pcstr alias_end = strchr(place, '\\');
            folder = alias_end ? alias_end + 1 : "";
        }
    }
    else
    {
        Msg("~ Found archive without ini header: %s", A.path.c_str());

        if (!strstr(A.path.c_str(), ".xdb"))
        {
            Msg("Assuming that [%s] is encrypted ShoC archive", A.path.c_str());
            shouldDecrypt = true;
        }
    }
    fs_entry_point += folder;
    if (entrypoint)
        fs_entry_point = entrypoint;

    // Read FileSystem
    A.open();
    u32 chunkSize = 0;
    u32 chunkCrc = 0;
    R_ASSERT3(GetArchiveChunkSignature(A, 1, chunkSize, chunkCrc), "Invalid archive index", A.path.c_str());

    string64 cacheName;
    xr_sprintf(cacheName, "vfs-index-%08x.cache", path_crc32(A.path.c_str(), u32(A.path.size())));
    string_path cachePath;
    update_path(cachePath, "$app_data_root$", cacheName);

    xr_vector<VfsIndexEntry> entries;
    std::deque<xr_string> names;
    IReader* cache = nullptr;
    if (!LoadVfsIndexCache(cachePath, A, chunkSize, chunkCrc, cache, entries))
    {
        IReader* hdr = OpenArchiveChunk(A, 1, shouldDecrypt);
        R_ASSERT(hdr);
        while (!hdr->eof())
        {
            archive_file_header header{ *hdr };
            const xr_string& name = names.emplace_back(header.name);
            entries.push_back({ name, header.crc, header.ptr, header.size_real, header.size_compr });
        }
        hdr->close();
        SaveVfsIndexCache(cachePath, A, chunkSize, chunkCrc, entries);
    }

    // One string for every entry: an archive holds tens of thousands of them.
    xr_string full = fs_entry_point;
    for (const VfsIndexEntry& entry : entries)
    {
        full.resize(fs_entry_point.size());
        full += entry.name;
        if (full.size() >= sizeof(string_path))
        {
            Msg("! '%s': the name of a file is too long: %s", A.path.c_str(), entry.name.data());
            continue;
        }
        Register(full.c_str(), A.vfs_idx, entry.crc, entry.ptr, entry.sizeReal, entry.sizeCompressed, A.modif);
    }
    if (cache)
        r_close(cache);
    m_configs_mounted.fetch_add(1, std::memory_order_relaxed);
} //-V773

void CLocatorAPI::archive::open()
{
    if (file)
        return;

    file = Platform::FileMapping(DiskName(path.c_str()));
    R_ASSERT3(file && file.size(), "Cannot map archive", path.c_str());
    size = file.size();
    if (const auto info = Platform::file_info(DiskName(path.c_str())))
        modif = u32(info->modified);
}

void CLocatorAPI::forget_archive_pages() const
{
    xr_vector<std::pair<const u8*, size_t>> views;
    for (const archive& A : m_archives)
        if (A.file)
            views.emplace_back(A.file.data(), A.file.size());
    // A tenth of a second for every gigabyte read, so nobody waits for it. An archive closed meanwhile is an address
    // nothing lies at, which is refused.
    TaskScheduler->AddJob(JobPriority::Low, "archive pages", [views = std::move(views)] {
        for (const auto& [base, size] : views)
            Platform::forget_mapped_pages(base, size);
    });
}

void CLocatorAPI::delete_orphan_indices(pcstr folder)
{
    for (const Platform::FolderEntry& entry : Platform::folder_entries(DiskName(folder)))
    {
        if (entry.folder || !entry.name.starts_with("vfs-index-") || !entry.name.ends_with(".cache"))
            continue;
        const std::string name = std::string(folder) + entry.name;
        std::FILE* const index = Platform::open_file(DiskName(name.c_str()), "rb");
        if (!index)
            continue;
        u32 head[2]{};
        string_path archive{};
        const bool known = std::fread(head, sizeof(head), 1, index) == 1 && head[0] == VFS_INDEX_CACHE_MAGIC &&
            head[1] >= VFS_INDEX_CACHE_VERSION && std::memchr(archive, 0, std::fread(archive, 1, sizeof(archive), index));
        std::fclose(index);
        // An archive that cannot be asked for, on a drive that is not there, is as good as gone: an index is made anew.
        if (!known || !Platform::file_info(DiskName(archive)))
            Platform::remove_file(DiskName(name.c_str()));
    }
}

void CLocatorAPI::archive::close() { file = {}; }

// Just the file name - the content gate matches manifest entries, which carry no path.
static pcstr archive_file_name(pcstr path)
{
    pcstr name = path;
    for (pcstr it = path; *it; ++it)
        if (*it == _DELIMITER || *it == '/')
            name = it + 1;
    return name;
}

// The same archive file reaches ProcessArchive under several spellings: `$arch_dir$` expands
// to `database\` while its aliases expand to `database\.\`, and the duplicate check
// compared those strings literally. Every archive was therefore opened, memory-mapped and
// indexed TWICE - a stock install reported "36 archives" for the 18 files actually on disk,
// with the file index and its memory doubled to match. Compare on a normalised key instead:
// identical files collapse, genuinely different paths still do not.
static void normalize_archive_key(pcstr path, string_path& out)
{
    xr_strcpy(out, path);
    xr_strlwr(out);

    // Collapse "\.\" segments and unify separators in place. These paths are absolute or
    // root-relative and no caller produces "..", so this is the whole normalisation needed.
    char* write = out;
    for (const char* read = out; *read;)
    {
        const bool separator = (*read == '\\' || *read == '/');
        if (separator && read[1] == '.' && (read[2] == '\\' || read[2] == '/'))
        {
            read += 2; // drop the "." segment, keep the separator that follows
            continue;
        }
        *write++ = separator ? '\\' : *read;
        ++read;
    }
    *write = '\0';
}

void CLocatorAPI::ProcessArchive(pcstr _path, size_t size)
{
    // find existing archive
    shared_str path = _path;

    string_path key;
    normalize_archive_key(_path, key);
    for (const auto& it : m_archives)
    {
        string_path existing;
        normalize_archive_key(it.path.c_str(), existing);
        if (xr_strcmp(existing, key) == 0)
            return;
    }

    // The content gate. Only bundle-shaped names are its business, and it wants the size the
    // directory scan reported rather than the mapped size, so a truncated file is refused
    // before A.open() ever touches it.
    if (!ContentPin::ShouldMount(archive_file_name(_path), size))
        return;

    m_archives.push_back(archive());
    archive& A = m_archives.back();
    A.vfs_idx = m_archives.size() - 1;
    A.path = path;

    A.open();
    // Its index says where a file lies in 32 bits.
    if (A.size > std::numeric_limits<u32>::max())
    {
        Msg("! The archive '%s' is %.1f GB: one may hold 4 GB at most, it is not mounted", _path, double(A.size) / (1024. * 1024. * 1024.));
        m_archives.pop_back();
        return;
    }

    // Name and size cannot catch a flipped bit inside a 400 MB bundle - corruption there is
    // size-preserving - and every step from here on answers malformed data with an assert:
    // GetArchiveChunkSignature via R_ASSERT3 in LoadArchive, and the auto_load read below via
    // CInifile's own. For content that turns the one realistic corruption into an
    // unrecoverable boot crash, so a bundle is validated first and its failure is routed to
    // repair. The order matters: the index is checked before the header is even parsed,
    // because a corrupt header is just as fatal and just as likely.
    const bool bundle = ContentPin::IsBundle(archive_file_name(_path));
    const auto refuse = [&](pcstr reason)
    {
        ContentPin::RecordSkipped(archive_file_name(_path), reason);
        // close() releases the mapping and the handles but not the header - nothing else ever
        // discards an archive mid-flight, so this is the only path that has to.
        xr_delete(A.header);
        A.close();
        m_archives.pop_back();
    };

    if (bundle)
    {
        u32 chunkSize = 0;
        u32 chunkCrc = 0;
        if (!GetArchiveChunkSignature(A, 1, chunkSize, chunkCrc))
        {
            refuse("invalid index");
            return;
        }
    }

    // Read header
    bool bProcessArchiveLoading = true;
    IReader* hdr = OpenArchiveChunk(A, CFS_HeaderChunkID, false);

    if (hdr)
    {
        A.header = xr_new<CInifile>(hdr, "archive_header");
        hdr->close();
        if (bundle && !A.header->line_exist("header", "auto_load"))
        {
            refuse("invalid header");
            return;
        }
        bProcessArchiveLoading = A.header->r_bool("header", "auto_load");
    }
    else if (bundle)
    {
        // Every bundle is written by the packaging script with a header chunk. Its absence
        // means the file is not the bundle its name claims to be.
        refuse("invalid header");
        return;
    }

    if (bProcessArchiveLoading || strstr(Core.Params, "-auto_load_arch"))
        LoadArchive(A);
    else
        A.close();
    CrashReporter::NoteArchive(A.path.c_str(), A.size, A.modif);
}

void CLocatorAPI::unload_archive(CLocatorAPI::archive& A)
{
    for (file* entry : m_files->beginning_with({}))
    {
        if (entry->vfs == A.vfs_idx)
            m_files->remove(*entry);
    }
    A.close();
    m_configs_mounted.fetch_add(1, std::memory_order_relaxed);
}

bool ignore_name(const char* _name)
{
    if (!strcmp(_name, "Thumbs.db"))
        return true; // ignore windows hidden Thumbs.db
    if (!strcmp(_name, ".svn"))
        return true; // ignore ".svn" folders
    if (!strcmp(_name, ".vs"))
        return true; // ignore ".vs" folders
    const size_t len = strlen(_name);
#define ENDS_WITH(n) (len > sizeof(n) && !strcmp(_name + len - (sizeof(n) - 1), n))
    if (ENDS_WITH("Thumbs.db"))
        return true;
    if (ENDS_WITH(".VC.db"))
        return true;
    if (ENDS_WITH(".VC.opendb"))
        return true;
    if (ENDS_WITH(".sln"))
        return true;
    if (ENDS_WITH(".pdb"))
        return true;
    if (ENDS_WITH(".ipdb"))
        return true;
    if (ENDS_WITH(".iobj"))
        return true;
#undef ENDS_WITH
    return false;
}

void CLocatorAPI::ProcessOne(pcstr path, const Platform::FolderEntry& entry)
{
    string_path N;
    strconcat(sizeof(N), N, path, entry.name.c_str());
    xr_strlwr(N);

    if (entry.hidden || ignore_name(N))
        return;

    if (entry.folder)
    {
        if (bNoRecurse)
            return;
        xr_strcat(N, DELIMITER);
        Register(N, VFS_STANDARD_FILE, 0, 0, 0, 0, u32(entry.modified));
        Recurse(N);
    }
    else
    {
        if (strext(N) && (0 == strncmp(strext(N), ".db", 3) || 0 == strncmp(strext(N), ".xdb", 4)))
            ProcessArchive(N, entry.size);
        else
            Register(N, VFS_STANDARD_FILE, 0, 0, size_kept(entry.size), size_kept(entry.size), u32(entry.modified));
    }
}

bool CLocatorAPI::Recurse(pcstr path)
{
    std::vector<Platform::FolderEntry> entries = Platform::folder_entries(DiskName(path));
    if (entries.empty() && !Platform::file_info(DiskName(*path ? path : ".")))
        return false;
    if (std::ranges::any_of(entries, [](const auto& entry) { return !xr_stricmp(entry.name.c_str(), ".xrignore"); }))
        return true;
    // Of two archives that hold one file the later of this order gives it.
    std::ranges::sort(entries, {}, &Platform::FolderEntry::name);
    for (const Platform::FolderEntry& entry : entries)
        if (!ignore_name(entry.name.c_str()))
            ProcessOne(path, entry);
    // insert self
    if (path[0] != '\0')
        Register(path, VFS_STANDARD_FILE, 0, 0, 0, 0, 0);

    return true;
}

void CLocatorAPI::setup_fs_path(pcstr fs_name, string_path& fs_path)
{
    xr_strcpy(fs_path, fs_name ? fs_name : "");
    pstr slash = strrchr(fs_path, _DELIMITER);
    if (!slash)
        slash = strrchr(fs_path, '/');
    if (!slash)
    {
        xr_strcpy(fs_path, "");
        return;
    }

    *(slash + 1) = 0;
}

void CLocatorAPI::setup_fs_path(pcstr fs_name)
{
    string_path fs_path;
    setup_fs_path(fs_name, fs_path);

    const std::string root = Platform::full_path(fs_path);
    FS_Path* path = xr_new<FS_Path>(root.c_str(), "", "", "", 0);
    m_paths.emplace(xr_strdup("$fs_root$"), path);

    Msg("$fs_root$ = %s", root.c_str());

    // Only a config named on the command line can be elsewhere: a start without one reads the
    // working folder's fsgame.ltx and behaves as it always did.
    if (fs_name && *fs_name)
    {
        const auto place = [](pcstr folder) {
            const std::string real = Platform::real_path(DiskName(folder));
            const std::string full = real.empty() ? Platform::full_path(folder) : real;
            return full.substr(0, full.find_last_not_of("\\/") + 1);
        };
        m_fs_config_elsewhere = xr_stricmp(place(root.c_str()).c_str(), place(Core.ApplicationPath).c_str()) != 0;
        if (m_fs_config_elsewhere)
            Msg("* The fs config lies outside the application folder: the installation is only read");
    }
}

IReader* CLocatorAPI::setup_fs_ltx(pcstr fs_name)
{
    setup_fs_path(fs_name);

    pcstr fs_file_name = FSLTX;
    if (fs_name && *fs_name)
        fs_file_name = fs_name;

    Log("using fs-ltx", fs_file_name);

    size_t file_size = 0;
    void* const buffer = FileDownload(fs_file_name, file_size);
    CHECK_OR_EXIT(buffer, make_string("Cannot open file \"%s\".\nCheck your working folder.", fs_file_name));
    return xr_new<CTempReader>(buffer, file_size, 0);
}

void CLocatorAPI::_initialize(pcstr fs_name)
{
    char _delimiter = '|'; //','
    if (m_Flags.is(flReady))
        return;
    CTimer t;
    t.Start();
    Log("Initializing File System...");
    const size_t M1 = Memory.mem_usage();

    // Before a single archive is opened: this decides which content bundles may be mounted.
    ContentPin::Load(Core.ApplicationPath);
    CrashReporter::SetContent(ContentPin::MetaDirectory(), ContentPin::ManifestLoaded());

    // scan root directory
    string4096 buf;

    //-----------------------------------------------------------
    {
        IReader* pFSltx = setup_fs_ltx(fs_name);

        // append all pathes
        string_path id, root, add, def, capt;
        pcstr lp_add, lp_def, lp_capt;
        string16 b_v;
        string4096 temp;

        while (!pFSltx->eof())
        {
            pFSltx->r_string(buf, sizeof buf);
            if (buf[0] == ';')
                continue;

            _GetItem(buf, 0, id, '=');

            if (0 == xr_strcmp(id, "$build_copy$"))
                continue;

            _GetItem(buf, 1, temp, '=');
            int cnt = _GetItemCount(temp, _delimiter);
            R_ASSERT2(cnt >= 3, temp);
            u32 fl = 0;
            _GetItem(temp, 0, b_v, _delimiter);

            if (CInifile::isBool(b_v))
                fl |= FS_Path::flRecurse;

            _GetItem(temp, 1, b_v, _delimiter);
            if (CInifile::isBool(b_v))
                fl |= FS_Path::flNotif;

            _GetItem(temp, 2, root, _delimiter);
            _GetItem(temp, 3, add, _delimiter);
            _GetItem(temp, 4, def, _delimiter);
            _GetItem(temp, 5, capt, _delimiter);
            xr_strlwr(id);

            xr_strlwr(root);
            lp_add = cnt >= 4 ? xr_strlwr(add) : nullptr;
            lp_def = cnt >= 5 ? def : nullptr;
            lp_capt = cnt >= 6 ? capt : nullptr;

            auto p_it = m_paths.find(root);

            // A plain relative root is the working folder's for the installation's own config, as it
            // always was, and the config's folder for one elsewhere: such a run keeps its app data,
            // logs and caches beside its config whatever folder it was started from.
            pcstr base = p_it != m_paths.end() ? p_it->second->m_Path : root;
            string_path anchored;
            if (p_it == m_paths.end() && m_fs_config_elsewhere && *root)
            {
                const bool rooted = *root == '\\' || *root == '/' || root[1] == ':';
                FS_Path* fsRoot = nullptr;
                if (!rooted && get_path("$fs_root$", &fsRoot))
                {
                    strconcat(sizeof(anchored), anchored, fsRoot->m_Path, root);
                    base = anchored;
                }
            }

            FS_Path* P = xr_new<FS_Path>(base, lp_add, lp_def, lp_capt, fl);
            bNoRecurse = !(fl & FS_Path::flRecurse);
            Recurse(P->m_Path);
            auto I = m_paths.emplace(xr_strdup(id), P);
            CHECK_OR_EXIT(I.second,
                "The file 'fsgame.ltx' is corrupted (it contains duplicated lines).\n"
                "Please reinstall the game or fix the problem manually.");
        }
        r_close(pFSltx);
        R_ASSERT(path_exist("$app_data_root$"));
    };

    const size_t M2 = Memory.mem_usage();
    Msg("FS: %zu files cached %zu archives, %zuKb memory used.", m_files->size(), m_archives.size(), (M2 - M1) / 1024);

    m_Flags.set(flReady, true);

    Msg("Init FileSystem %f sec", t.GetElapsed_sec());
    //-----------------------------------------------------------
    if (pcstr overlay = strstr(Core.Params, "-overlaypath "))
    {
        string1024 c_newAppPathRoot{};
        scan(overlay + 13, until(" ", c_newAppPathRoot));
        FS_Path* pLogsPath = get_path("$logs$");
        FS_Path* pAppdataPath = get_path("$app_data_root$");

        if (pLogsPath)
            pLogsPath->_set_root(c_newAppPathRoot);
        if (pAppdataPath)
        {
            pAppdataPath->_set_root(c_newAppPathRoot);
            rescan_path(pAppdataPath->m_Path, pAppdataPath->m_Flags.is(FS_Path::flRecurse));
        }
    }

    //-----------------------------------------------------------

    CreateLog(nullptr != strstr(Core.Params, "-nolog"));
    xrDebug::OnFilesystemInitialized();

    // XMS modules mount on top of everything fsgame.ltx brought in
    if (!strstr(Core.Params, "-no_xms"))
        XMS::InitializeAndMount();
}

void CLocatorAPI::_destroy()
{
    m_files = xr_make_unique<FileIndex>();

    for (auto& it : m_paths)
    {
        auto str = pstr(it.first);
        xr_free(str);
        xr_delete(it.second);
    }
    m_paths.clear();

    for (auto& it : m_archives)
    {
        xr_delete(it.header);
        it.close();
    }
    m_archives.clear();

    m_registered = 0;
    m_fs_config_elsewhere = false;
    m_Flags.zero();

    CloseLog();
}

const CLocatorAPI::file* CLocatorAPI::GetFileDesc(pcstr path)
{
    return find_file(path);
}

u32 CLocatorAPI::ContentChecksum(pcstr path)
{
    const file* desc = GetFileDesc(path);
    if (!desc)
        return 0;
    if (desc->vfs != VFS_STANDARD_FILE)
        return desc->crc;
    IReader* reader = r_open(path);
    if (!reader)
        return 0;
    const u32 sum = crc32(reader->pointer(), u32(reader->length()));
    r_close(reader);
    return sum;
}

const CLocatorAPI::file* CLocatorAPI::xms_register(pcstr vpath, u32 size, u32 modif)
{
    // A module's file may lie in folders the game has none of (gamedata\particles\...). Register enters only the
    // folder the file is in, so the folders above it are entered here, as a scan enters the folders it walks: a
    // listing of such a folder (file_list of gamedata\particles\) finds the module's files.
    const xr_string path = vpath;
    xr_vector<xr_string> missing;
    for (size_t end = path.rfind(_DELIMITER); end != xr_string::npos && end > 0; end = path.rfind(_DELIMITER, end - 1))
    {
        xr_string name = path.substr(0, end + 1);
        if (m_files->find(name))
            break;
        missing.push_back(std::move(name));
    }
    for (auto it = missing.rbegin(); it != missing.rend(); ++it)
        Register(it->c_str(), VFS_STANDARD_FILE, 0, 0, 0, 0, 0);
    return Register(vpath, VFS_STANDARD_FILE, 0, 0, size, size, modif);
}

FileStatus CLocatorAPI::exist(pcstr fn, FSType fsType /*= FSType::Virtual*/)
{
    const auto asked = [fsType](FSType kind) { return (fsType & kind) == kind; };
    if (asked(FSType::Virtual) && find_file(fn))
        return FileStatus(true, false);
    if (asked(FSType::External))
        return FileStatus(Platform::file_info(DiskName(fn)).has_value(), true);
    return FileStatus(false, false);
}

FileStatus CLocatorAPI::exist(pcstr path, pcstr name, FSType fsType /*= FSType::Virtual*/)
{
    string_path temp;
    update_path(temp, path, name);
    return exist(temp, fsType);
}

FileStatus CLocatorAPI::exist(string_path& fn, pcstr path, pcstr name, FSType fsType /*= FSType::Virtual*/)
{
    update_path(fn, path, name);
    return exist(fn, fsType);
}

FileStatus CLocatorAPI::exist(
    string_path& fn, pcstr path, pcstr name, pcstr ext, FSType fsType /*= FSType::Virtual*/)
{
    string_path nm;
    strconcat(sizeof nm, nm, name, ext);
    update_path(fn, path, nm);
    return exist(fn, fsType);
}

FileStatus CLocatorAPI::exist_newest(
    string_path& fn, pcstr path, pcstr name, std::initializer_list<pcstr> extensions, FSType fsType)
{
    FileStatus found(false, false);
    u32 newest = 0;
    for (pcstr ext : extensions)
    {
        string_path candidate;
        const FileStatus status = exist(candidate, path, name, ext, fsType);
        if (!status)
            continue;
        const file* desc = status.External ? nullptr : GetFileDesc(candidate);
        const u32 order = desc ? desc->order : 0;
        if (!found || order > newest)
        {
            found = status;
            newest = order;
            xr_strcpy(fn, candidate);
        }
    }
    return found;
}

xr_vector<pstr>* CLocatorAPI::file_list_open(pcstr initial, pcstr folder, u32 flags)
{
    string_path N;
    R_ASSERT(initial && initial[0]);
    update_path(N, initial, folder);
    return file_list_open(N, flags);
}

xr_vector<pstr>* CLocatorAPI::file_list_open(pcstr _path, u32 flags)
{
    R_ASSERT(_path);
    VERIFY(flags);
    check_pathes();

    string_path N;

    if (path_exist(_path))
        update_path(N, _path, "");
    else
        xr_strcpy(N, sizeof N, _path);

    if (!m_files->find(N))
        return nullptr;

    xr_vector<char*>* dest = xr_new<xr_vector<char*>>();

    size_t base_len = xr_strlen(N);
    for (const file* record : m_files->beginning_with(N))
    {
        const file& entry = *record;
        if (!entry.name[base_len])
            continue; // the folder itself
        const char* end_symbol = entry.name + xr_strlen(entry.name) - 1;
        if (*end_symbol != _DELIMITER)
        {
            // file
            if ((flags & FS_ListFiles) == 0)
                continue;

            const char* entry_begin = entry.name + base_len;
            if (flags & FS_RootOnly && strchr(entry_begin, _DELIMITER))
                continue; // folder in folder
            dest->push_back(xr_strdup(entry_begin));
            pstr fname = dest->back();
            if (flags & FS_ClampExt)
                if (strext(fname))
                    *strext(fname) = 0;
        }
        else
        {
            // folder
            if ((flags & FS_ListFolders) == 0)
                continue;
            const char* entry_begin = entry.name + base_len;

            if (flags & FS_RootOnly && strchr(entry_begin, _DELIMITER) != end_symbol)
                continue; // folder in folder

            dest->push_back(xr_strdup(entry_begin));
        }
    }
    return dest;
}

void CLocatorAPI::file_list_close(xr_vector<pstr>*& lst)
{
    if (lst)
    {
        for (xr_vector<char*>::iterator I = lst->begin(); I != lst->end(); ++I)
            xr_free(*I);
        xr_delete(lst);
    }
}

xr_vector<pcstr> CLocatorAPI::names_beginning_with(pcstr prefix)
{
    check_pathes();
    const xr_vector<file*> files = m_files->beginning_with(prefix);
    xr_vector<pcstr> names(files.size());
    std::ranges::transform(files, names.begin(), &file::name);
    return names;
}

size_t CLocatorAPI::file_list(FS_FileSet& dest, pcstr path, u32 flags /*= FS_ListFiles*/, pcstr mask /*= nullptr*/)
{
    R_ASSERT(path);
    VERIFY(flags);
    check_pathes();

    string_path N;
    if (path_exist(path))
        update_path(N, path, "");
    else
        xr_strcpy(N, sizeof N, path);

    if (!m_files->find(N))
        return 0;

    xr_vector<xr_string> masks;
    _SequenceToList(masks, mask);
    bool b_mask = !masks.empty();

    size_t base_len = xr_strlen(N);
    for (const file* record : m_files->beginning_with(N))
    {
        const file& entry = *record;
        if (!entry.name[base_len])
            continue; // the folder itself
        pcstr end_symbol = entry.name + xr_strlen(entry.name) - 1;
        if (*end_symbol != _DELIMITER)
        {
            // file
            if ((flags & FS_ListFiles) == 0)
                continue;
            pcstr entry_begin = entry.name + base_len;
            if (flags & FS_RootOnly && strchr(entry_begin, _DELIMITER))
                continue; // folder in folder
            // check extension
            if (b_mask)
            {
                bool bOK = false;
                for (const auto& it : masks)
                {
                    if (PatternMatch(entry_begin, it.c_str()))
                    {
                        bOK = true;
                        break;
                    }
                }
                if (!bOK)
                    continue;
            }
            FS_File file;
            if (flags & FS_FullName)
                file.name = entry.name;
            else if (flags & FS_ClampExt)
                file.name = xr_path_with_extension(entry_begin, "");
            else
                file.name = entry_begin;
            u32 fl = entry.vfs != VFS_STANDARD_FILE ? FS_File::flVFS : 0;
            file.size = entry.size_real;
            file.time_write = entry.modif;
            file.attrib = fl;
            dest.insert(file);
        }
        else
        {
            // folder
            if ((flags & FS_ListFolders) == 0)
                continue;
            pcstr entry_begin = entry.name + base_len;

            if (flags & FS_RootOnly && strchr(entry_begin, _DELIMITER) != end_symbol)
                continue; // folder in folder
            u32 fl = FS_File::flSubDir | (entry.vfs ? FS_File::flVFS : 0);
            dest.insert(FS_File(entry_begin, entry.size_real, entry.modif, fl));
        }
    }
    return dest.size();
}

CLocatorAPI::Place CLocatorAPI::place_of(const file& desc) const
{
    if (desc.vfs == VFS_STANDARD_FILE)
    {
        // A file of a module's overlay lies in the module's folder and not at the path it is known by.
        const pcstr of_module = XMS::ResolvePhysical(desc.name);
        return {.on_disk = of_module ? of_module : desc.name};
    }
    const archive& A = m_archives[desc.vfs];
    if (desc.ptr > A.file.size() || desc.size_compressed > A.file.size() - desc.ptr)
        return {};
    return {.archived = {A.file.data() + desc.ptr, desc.size_compressed}, .packed = desc.size_real != desc.size_compressed};
}

CLocatorAPI::Place CLocatorAPI::place_of(pcstr name) const
{
    string_path known;
    xr_strcpy(known, name);
    const file* const desc = m_files->find(xr_strlwr(known));
    return desc ? place_of(*desc) : Place{.on_disk = name};
}

IReader* CLocatorAPI::file_from_disk(pcstr fname, const file& desc)
{
    if (desc.size_real < 16 * 1024)
        return xr_new<CFileReader>(fname);
    return xr_new<CVirtualFileReader>(fname);
}

IReader* CLocatorAPI::file_from_archive(pcstr fname, const file& desc)
{
    const archive& A = m_archives[desc.vfs];
    const Place place = place_of(desc);
    const u8* const source = place.archived.data();
    if (!source)
    {
        Msg("! '%s' lies past the end of the archive '%s'", fname, A.path.c_str());
        return nullptr;
    }
    if (!place.packed)
        return xr_new<IReader>(const_cast<u8*>(source), desc.size_real);

    // No byte of a packed file stands for more than this.
    constexpr size_t most = 256;
    if (desc.size_real / most > desc.size_compressed)
    {
        Msg("! '%s' of the archive '%s' cannot be %u bytes long", fname, A.path.c_str(), desc.size_real);
        return nullptr;
    }

    u8* dest = xr_alloc<u8>(desc.size_real);
    const size_t decompressedSize = rtc_decompress(dest, desc.size_real, source, desc.size_compressed);
    R_ASSERT3_CURE(decompressedSize == desc.size_real, "cannot decompress archived file", fname,
    {
        xr_free(dest);
        return nullptr;
    });
    return xr_new<CTempReader>(dest, desc.size_real, 0);
}

bool CLocatorAPI::check_for_file(pcstr path, pcstr _fname, string_path& fname, const file*& desc)
{
    check_pathes();

    // correct path
    xr_strcpy(fname, _fname);
    xr_strlwr(fname);

    if (path && path[0])
        update_path(fname, path, fname);

    // Search entry
    desc = m_files->find(fname);
    if (!desc)
    {
        if (!exist(fname, FSType::External))
            return false;
        const file* extFile = RegisterExternal(fname);
        if (!extFile)
            return false;
        desc = extFile;
    }
    ++dwOpenCounter;
    return true;
}

IReader* CLocatorAPI::r_open(pcstr path, pcstr _fname)
{
    const Hitches::Scope work(Hitches::Work::File, _fname);
    string_path fname;
    const file* desc = nullptr;
    if (!check_for_file(path, _fname, fname, desc))
        return nullptr;
    if (VFS_STANDARD_FILE != desc->vfs)
        return file_from_archive(fname, *desc);

    return file_from_disk(place_of(*desc).on_disk, *desc);
}

void CLocatorAPI::r_close(IReader*& fs)
{
    xr_delete(fs);
}

// Module folders are read-only BY CODE, not by convention: a write aimed
// inside a mounted module root is refused outright. A write to a gamedata
// path that an XMS overlay currently shadows is legal (it lands in gamedata
// as always) but reads would keep coming from the module - say so in the log
// instead of leaving a silent divergence.
static bool xms_deny_write(pcstr fname)
{
    if (XMS::LayerOfPath(fname))
    {
        Msg("! XMS: refused write into module folder: %s", fname);
        return true;
    }
    if (const CLocatorAPI::file* desc = FS.GetFileDesc(fname))
        if (XMS::ResolvePhysical(desc->name))
            Msg("~ XMS: writing to '%s' which an XMS overlay shadows - reads will still see the module", fname);
    return false;
}

IWriter* CLocatorAPI::w_open(pcstr path, pcstr _fname)
{
    string_path fname;
    xr_strcpy(fname, _fname);
    xr_strlwr(fname); //,".$");

    if (path && path[0])
        update_path(fname, path, fname);
    if (xms_deny_write(fname))
        return nullptr;
    CFileWriter* W = xr_new<CFileWriter>(fname);
    return W;
}

void CLocatorAPI::w_close(IWriter*& S)
{
    if (S)
    {
        R_ASSERT(S->fName.size());
        string_path fname;
        xr_strcpy(fname, sizeof fname, S->fName.c_str());
        const bool whole = S->valid();
        xr_delete(S);
        if (whole)
            RegisterExternal(fname);
        else
            Msg("! '%s' is not written whole", fname);
    }
}

bool CLocatorAPI::replace_file(pcstr path, const void* data, size_t size, bool durable)
{
    string_path name;
    xr_strcpy(name, path);
    xr_strlwr(name);
    if (xms_deny_write(name))
        return false;
    if (const std::error_code error = Platform::replace_file(DiskName(name), Platform::bytes_of(data, size), durable))
    {
        Msg("! '%s' is not written: %s", name, Platform::error_text(error.value()).c_str());
        return false;
    }
    RegisterExternal(name);
    return true;
}

CLocatorAPI::file* CLocatorAPI::find_file(pcstr name)
{
    check_pathes();
    return m_files->find(name);
}

bool CLocatorAPI::dir_delete(pcstr initial, pcstr nm, bool remove_files)
{
    string_path fpath;
    if (initial && initial[0])
        update_path(fpath, initial, nm);
    else
        xr_strcpy(fpath, sizeof fpath, nm);

    const file* const root = find_file(fpath);
    if (!root)
        return true;

    // The name of a file may begin the names of its neighbours.
    const bool one_file = fpath[xr_strlen(fpath) - 1] != _DELIMITER;
    xr_vector<file*> folders;
    for (file* entry : m_files->beginning_with(fpath))
    {
        if (one_file && entry != root)
            continue;
        if (entry->name[xr_strlen(entry->name) - 1] == _DELIMITER)
        {
            folders.push_back(entry);
            continue;
        }
        if (!remove_files)
            return false;
        Platform::remove_file(DiskName(entry->name));
        m_files->remove(*entry);
    }
    // A folder comes before what is in it, so the last ones are the deepest.
    for (file* folder : folders | std::views::reverse)
    {
        Platform::remove_empty_folder(DiskName(folder->name));
        m_files->remove(*folder);
    }
    return true;
}

void CLocatorAPI::file_delete(pcstr path, pcstr nm)
{
    string_path fname;
    if (path && path[0])
        update_path(fname, path, nm);
    else
        xr_strcpy(fname, sizeof fname, nm);

    if (file* entry = find_file(fname))
    {
        Platform::remove_file(DiskName(entry->name));
        m_files->remove(*entry);
    }
}

void CLocatorAPI::file_copy(pcstr src, pcstr dest)
{
    if (exist(src))
    {
        if (IReader* source = r_open(src))
        {
            // A file that holds the bytes already is not touched, and who asks for its age has just had it copied.
            if (replace_file(dest, source->begin(), source->length(), false))
                set_file_age(dest, u32(std::time(nullptr)));
            r_close(source);
        }
    }
}

bool CLocatorAPI::file_rename(pcstr src, pcstr dest, bool overwrite)
{
    if (!xr_stricmp(src, dest))
        return true;

    file* const source = find_file(src);
    if (!source || (find_file(dest) && !overwrite))
        return false;

    VerifyPath(dest);
    if (const std::error_code error = Platform::rename(DiskName(src), DiskName(dest), overwrite))
    {
        Msg("! '%s' is not renamed to '%s': %s", src, dest, Platform::error_text(error.value()).c_str());
        return false;
    }

    string_path new_name;
    xr_strcpy(new_name, dest);
    file renamed_file = *source;
    renamed_file.name = xr_strlwr(new_name);
    m_files->remove(*source);
    bool added = false;
    m_files->add(renamed_file, added);
    m_files_added.fetch_add(1, std::memory_order_relaxed);
    return true;
}

int CLocatorAPI::file_length(pcstr src)
{
    if (const file* known = find_file(src))
        return known->size_real;
    const auto info = Platform::file_info(DiskName(src));
    return info ? int(std::min<u64>(info->size, std::numeric_limits<int>::max())) : -1;
}

bool CLocatorAPI::path_exist(pcstr path)
{
    return m_paths.find(path) != m_paths.end();
}

FS_Path* CLocatorAPI::append_path(pcstr path_alias, pcstr root, pcstr add, bool recursive)
{
    VERIFY(root /**&&root[0]**/);
    VERIFY(false == path_exist(path_alias));
    FS_Path* P = xr_new<FS_Path>(root, add, nullptr, nullptr, 0);
    bNoRecurse = !recursive;
    Recurse(P->m_Path);
    m_paths.emplace(xr_strdup(path_alias), P);
    return P;
}

FS_Path* CLocatorAPI::get_path(pcstr path)
{
    const auto P = m_paths.find(path);
    R_ASSERT2(P != m_paths.end(), path);
    return P->second;
}

bool CLocatorAPI::get_path(pcstr path, FS_Path** outPath)
{
    const auto P = m_paths.find(path);

    if (P != m_paths.end())
    {
        if (outPath)
            *outPath = P->second;
        return true;
    }

    return false;
}

pcstr CLocatorAPI::update_path(string_path& dest, pcstr initial, pcstr src, bool crashOnNotFound /*= true*/)
{
    FS_Path* path;
    if (!get_path(initial, &path))
    {
        R_ASSERT3(!crashOnNotFound, "Failed to find FS path", initial);
        return nullptr;
    }

    return path->_update(dest, src);
}

u32 CLocatorAPI::get_file_age(pcstr nm)
{
    const file* known = find_file(nm);
    return known ? known->modif : u32(-1);
}

void CLocatorAPI::set_file_age(pcstr nm, u32 age)
{
    check_pathes();

    if (const std::error_code error = Platform::set_modified(DiskName(nm), age))
        Msg("! Can't set file age: '%s'. Error: '%s'", nm, Platform::error_text(error.value()).c_str());
    else
    {
        // update record
        if (file* known = find_file(nm))
            known->modif = age;
    }
}

void CLocatorAPI::rescan_path(pcstr full_path, bool bRecurse)
{
    const size_t base_len = xr_strlen(full_path);
    for (file* entry : m_files->beginning_with(full_path))
    {
        if (entry->vfs != VFS_STANDARD_FILE || (!bRecurse && strchr(entry->name + base_len, _DELIMITER)))
            continue;
        m_files->remove(*entry);
    }
    bNoRecurse = !bRecurse;
    Recurse(full_path);
    // re-assert module overlays that the erase pass above dropped
    XMS::OnRescanPath(full_path);

    if (FS_Path* configs = nullptr; get_path("$game_config$", &configs))
    {
        const std::string_view scanned{full_path}, folder{configs->m_Path};
        if (scanned.starts_with(folder) || folder.starts_with(scanned))
            m_configs_mounted.fetch_add(1, std::memory_order_relaxed);
    }
}

void CLocatorAPI::rescan_pathes()
{
    m_Flags.set(flNeedRescan, false);
    for (const auto& it : m_paths)
    {
        FS_Path* P = it.second;
        if (P->m_Flags.is(FS_Path::flNeedRescan))
        {
            rescan_path(P->m_Path, P->m_Flags.is(FS_Path::flRecurse));
            P->m_Flags.set(FS_Path::flNeedRescan, false);
        }
    }
}

void CLocatorAPI::lock_rescan() { m_iLockRescan++; }
void CLocatorAPI::unlock_rescan()
{
    m_iLockRescan--;
    VERIFY(m_iLockRescan >= 0);
    if (0 == m_iLockRescan && m_Flags.is(flNeedRescan))
        rescan_pathes();
}

void CLocatorAPI::check_pathes()
{
    if (m_Flags.is(flNeedRescan) && 0 == m_iLockRescan)
    {
        lock_rescan();
        rescan_pathes();
        unlock_rescan();
    }
}

CLocatorAPI::archive_file_header::archive_file_header(IReader& reader)
{
    size = reader.r_u16();
    size_real = reader.r_u32();
    size_compr = reader.r_u32();
    crc = reader.r_u32();

    // size comes from the archive; below ELEMENTS_SIZE the subtraction underflows and the name
    // read runs off the stack buffer. An entry like that is empty, not fatal.
    const size_t name_length = size >= ELEMENTS_SIZE ? size - ELEMENTS_SIZE : sizeof(name);
    if (size < ELEMENTS_SIZE || name_length >= sizeof(name))
    {
        name[0] = 0;
        ptr = 0;
        constexpr size_t read = ELEMENTS_SIZE - sizeof(ptr);
        reader.advance(size > read ? size - read : 0);
        return;
    }

    reader.r(&name, name_length);
    name[name_length] = 0;

    ptr = reader.r_u32();
}

CLocatorAPI::archive_file_header::archive_file_header(IWriter& writer,
    pcstr file_name, u32 real_size, u32 compressed_size, u32 crc_sum, u32 pointer
)
    : size_real(real_size),
      size_compr(compressed_size),
      crc(crc_sum),
      ptr(pointer)
{
    const size_t file_name_size = (xr_strlen(file_name) + 0) * sizeof(char);
    const size_t buffer_size = file_name_size + ELEMENTS_SIZE;
    VERIFY(buffer_size <= size_t(u16(-1)));
    size = u16(buffer_size);

    writer.w_u16(size);
    writer.w_u32(size_real);
    writer.w_u32(size_compr);
    writer.w_u32(crc);

    writer.w(file_name, file_name_size);
    xr_strcpy(name, file_name);

    writer.w_u32(ptr);
}
