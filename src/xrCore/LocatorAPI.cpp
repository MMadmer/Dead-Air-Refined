// LocatorAPI.cpp: implementation of the CLocatorAPI class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop // huh?

#include <direct.h>
#include <sys/stat.h>
#include <sys/utime.h>

#include "FileIndex.h"
#include "FS_internal.h"
#include "stream_reader.h"
#include "file_stream_reader.h"
#include "Hitches.h"
#include "Crypto/trivial_encryptor.h"

#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <ranges>

constexpr size_t VFS_STANDARD_FILE = std::numeric_limits<size_t>::max();

#include "xrCore/XMS/xms_core.h"
#include "xrCore/Content/ContentPin.h"
constexpr u32 VFS_INDEX_CACHE_MAGIC = 0x31494656;
constexpr u32 VFS_INDEX_CACHE_VERSION = 6; // after it the archive's full path, in this version and any later
constexpr u32 MAX_VFS_INDEX_ENTRIES = 2'000'000;

namespace
{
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
        std::memcpy(&type, archive.mappedBase + position, sizeof(type));
        std::memcpy(&size, archive.mappedBase + position + sizeof(type), sizeof(size));
        position += sizeof(u32) * 2;
        if (size > archive.size - position)
            return false;
        if ((type & ~CFS_CompressMark) == chunkId)
        {
            chunkSize = size;
            chunkCrc = crc32(archive.mappedBase + position, size);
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

std::string full_path(const CLocatorAPI::archive& archive)
{
    std::error_code error;
    return std::filesystem::absolute(archive.path.c_str(), error).string();
}

// The entries' names are read in place: `reader` stays open for as long as they are used.
bool LoadVfsIndexCache(pcstr cachePath, const CLocatorAPI::archive& archive, u32 chunkSize, u32 chunkCrc,
    IReader*& reader, xr_vector<VfsIndexEntry>& entries)
{
    // Asked of the disk: the file may have been deleted since the folder was listed (delete_orphan_indices).
    std::error_code error;
    reader = std::filesystem::exists(cachePath, error) ? FS.r_open(cachePath) : nullptr;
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

    xr_string temporaryPath = cachePath;
    temporaryPath += ".tmp";
    if (writer.save_to(temporaryPath.c_str()))
        FS.file_rename(temporaryPath.c_str(), cachePath, true);
}
}

const u32 BIG_FILE_READER_WINDOW_SIZE = 1024 * 1024;

xr_unique_ptr<CLocatorAPI> xr_FS;

static constexpr pcstr FSLTX = "fsgame.ltx";

CLocatorAPI::CLocatorAPI() : m_files(xr_make_unique<FileIndex>())
{
    m_Flags.zero();
    // get page size
    SYSTEM_INFO sys_inf;
    GetSystemInfo(&sys_inf);
    dwAllocGranularity = sys_inf.dwAllocationGranularity;
    m_iLockRescan = 0;
    dwOpenCounter = 0;
}

CLocatorAPI::~CLocatorAPI()
{
    VERIFY(0 == m_iLockRescan);
}

const CLocatorAPI::file* CLocatorAPI::RegisterExternal(pcstr name)
{
    struct stat buffer;
    if (stat(name, &buffer) == -1)
        return nullptr;
    return Register(name, size_t(-1), 0, 0, buffer.st_size, buffer.st_size, u32(buffer.st_mtime));
}

const CLocatorAPI::file* CLocatorAPI::Register(
    pcstr name, size_t vfs, u32 crc, u32 ptr, u32 size_real, u32 size_compressed, u32 modif)
{
    // A full path, as long as the folders around it: a root of any depth the system takes.
    string_path temp_file_name;
    xr_strcpy(temp_file_name, sizeof temp_file_name, name);
    xr_fs_strlwr(temp_file_name);

    restore_path_separators(temp_file_name);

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
        if (!exist(path))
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

IReader* open_chunk(void* ptr, u32 ID, pcstr archiveName, size_t archiveSize, bool shouldDecrypt = false)
{
    u32 dwType = INVALID_SET_FILE_POINTER;
    size_t dwSize = 0;
    DWORD read_byte;
    u32 pt = SetFilePointer(ptr, 0, nullptr, FILE_BEGIN);
    VERIFY(pt != INVALID_SET_FILE_POINTER);

    while (true)
    {
        bool res = ReadFile(ptr, &dwType, 4, &read_byte, nullptr);

        if (read_byte == 0)
            return nullptr;

        u32 tempSize = 0;
        res = ReadFile(ptr, &tempSize, 4, &read_byte, nullptr);
        dwSize = tempSize;

        if (read_byte == 0)
            return nullptr;

        if ((dwType & ~CFS_CompressMark) == ID)
        {
            // A corrupt chunk size would ask the allocator for gigabytes.
            if (dwSize == 0 || dwSize > (1u << 30))
                return nullptr;
            u8* src_data = xr_alloc<u8>(dwSize);
            res = ReadFile(ptr, src_data, dwSize, &read_byte, nullptr);

            VERIFY(res && (read_byte == dwSize));
            if (dwType & CFS_CompressMark)
            {
                u8* dest = nullptr;
                size_t dest_sz = 0;

                if (shouldDecrypt) // Try WW key first
                    g_trivial_encryptor.decode(src_data, dwSize, src_data);

                bool result = _decompressLZ(&dest, &dest_sz, src_data, dwSize, archiveSize);

                if (!result && shouldDecrypt)
                {
                    // Let's try to decode with RU key
                    g_trivial_encryptor.encode(src_data, dwSize, src_data); // rollback
                    g_trivial_encryptor.decode(src_data, dwSize, src_data, trivial_encryptor::key_flag::russian);
                    result = _decompressLZ(&dest, &dest_sz, src_data, dwSize, archiveSize);
                }
                R_ASSERT3(result, "Can't decompress archive", archiveName);

                xr_free(src_data);
                return xr_new<CTempReader>(dest, dest_sz, 0);
            }
            return xr_new<CTempReader>(src_data, dwSize, 0);
        }

        pt = SetFilePointer(ptr, dwSize, nullptr, FILE_CURRENT);
        if (pt == INVALID_SET_FILE_POINTER)
            return nullptr;
    }
    return nullptr;
};

void CLocatorAPI::LoadArchive(archive& A, pcstr entrypoint)
{
    // Create base path
    string_path fs_entry_point;
    bool shouldDecrypt = false;
    fs_entry_point[0] = 0;
    if (A.header)
    {
        shared_str read_path = A.header->r_string("header", "entry_point");
        if (0 == xr_stricmp(read_path.c_str(), "gamedata"))
        {
            read_path = "$fs_root$";
            FS_Path* root = nullptr;
            if (get_path(read_path.c_str(), &root))
            {
                xr_strcpy(fs_entry_point, sizeof fs_entry_point, root->m_Path);
            }
            xr_strcat(fs_entry_point, "gamedata" DELIMITER);
        }
        else
        {
            string256 alias_name;
            alias_name[0] = 0;
            R_ASSERT2(*read_path.c_str() == '$', read_path.c_str());

            int count = sscanf(read_path.c_str(), "%[^\\]s", alias_name);
            R_ASSERT2(count == 1, read_path.c_str());

            FS_Path* root = nullptr;
            if (get_path("$fs_root$", &root))
            {
                // R_ASSERT3 (root, "path not found ", alias_name);
                xr_strcpy(fs_entry_point, sizeof fs_entry_point, root->m_Path);
            }
            xr_strcat(fs_entry_point, sizeof fs_entry_point, read_path.c_str() + xr_strlen(alias_name) + 1);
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
        FS_Path* root = nullptr;
        if (get_path("$fs_root$", &root))
        {
            xr_strcpy(fs_entry_point, sizeof fs_entry_point, root->m_Path);
        }
        xr_strcat(fs_entry_point, "gamedata" DELIMITER);
    }
    if (entrypoint)
        xr_strcpy(fs_entry_point, sizeof fs_entry_point, entrypoint);

    // Read FileSystem
    A.open();
    u32 chunkSize = 0;
    u32 chunkCrc = 0;
    R_ASSERT3(GetArchiveChunkSignature(A, 1, chunkSize, chunkCrc), "Invalid archive index", A.path.c_str());

    string64 cacheName;
    xr_sprintf(cacheName, "vfs-index-%08x.cache", path_crc32(A.path.c_str(), A.path.size()));
    string_path cachePath;
    update_path(cachePath, "$app_data_root$", cacheName);

    xr_vector<VfsIndexEntry> entries;
    std::deque<xr_string> names;
    IReader* cache = nullptr;
    if (!LoadVfsIndexCache(cachePath, A, chunkSize, chunkCrc, cache, entries))
    {
        IReader* hdr = open_chunk(A.hSrcFile, 1, A.path.c_str(), A.size, shouldDecrypt);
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

    for (const VfsIndexEntry& entry : entries)
    {
        string_path full;
        strconcat(full, fs_entry_point, entry.name.data());
        Register(full, A.vfs_idx, entry.crc, entry.ptr, entry.sizeReal, entry.sizeCompressed, A.modif);
    }
    if (cache)
        r_close(cache);
} //-V773

void CLocatorAPI::archive::open()
{
    struct stat file_info;
    // Open the file
    if (hSrcFile && hSrcMap)
        return;

    hSrcFile = CreateFile(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    R_ASSERT(hSrcFile != INVALID_HANDLE_VALUE);
    hSrcMap = CreateFileMapping(hSrcFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
    R_ASSERT(hSrcMap != INVALID_HANDLE_VALUE);
    stat(path.c_str(), &file_info);
    modif = file_info.st_mtime;
    size = file_info.st_size;
    R_ASSERT(size > 0);

    mappedBase = static_cast<u8*>(MapViewOfFile(hSrcMap, FILE_MAP_READ, 0, 0, 0));
    R_ASSERT3(mappedBase, "Cannot map archive", path.c_str());
}

void CLocatorAPI::forget_archive_pages() const
{
    xr_vector<std::pair<u8*, size_t>> views;
    for (const archive& A : m_archives)
        if (A.mappedBase)
            views.emplace_back(A.mappedBase, A.size);
    // Unlocking what is not locked only takes the pages out of the working set: they stay in the system's file cache. It
    // takes a tenth of a second for every gigabyte read, so a thread of its own does it, in steps: the pages' lock is the
    // process's. An archive closed meanwhile is an address nothing lies at, which is refused.
    Threading::SpawnThread("Archive pages", [views = std::move(views)] {
        Threading::SetCurrentThreadPriorityLevel(Threading::priority_level::lowest);
        constexpr size_t step = size_t(4) << 20;
        for (const auto& [base, size] : views)
            for (size_t at = 0; at < size; at += step)
                VirtualUnlock(base + at, std::min(step, size - at));
    });
}

void CLocatorAPI::delete_orphan_indices(pcstr folder)
{
    std::error_code error;
    xr_vector<std::filesystem::path> orphans;
    for (std::filesystem::directory_iterator file{ folder, error }, end; !error && file != end; file.increment(error))
    {
        const std::filesystem::path& name = file->path();
        if (!name.filename().u8string().starts_with(u8"vfs-index-") || name.extension() != ".cache")
            continue;
        u32 head[2]{};
        std::string archive;
        std::ifstream index{ name, std::ios::binary };
        const bool known = index.read(reinterpret_cast<char*>(head), sizeof(head)) && head[0] == VFS_INDEX_CACHE_MAGIC &&
            head[1] >= VFS_INDEX_CACHE_VERSION && std::getline(index, archive, '\0') && archive.size() < sizeof(string_path);
        // An archive that cannot be asked for, on a drive that is not there, is as good as gone: an index is made anew.
        std::error_code away;
        if (!known || !std::filesystem::exists(archive, away))
            orphans.push_back(name);
    }
    for (const std::filesystem::path& orphan : orphans)
        std::filesystem::remove(orphan, error);
}

void CLocatorAPI::archive::close()
{
    if (mappedBase)
        UnmapViewOfFile(mappedBase);
    mappedBase = nullptr;

    CloseHandle(hSrcMap);
    hSrcMap = nullptr;
    CloseHandle(hSrcFile);
    hSrcFile = nullptr;
}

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
    IReader* hdr = open_chunk(A.hSrcFile, CFS_HeaderChunkID, A.path.c_str(), A.size);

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
}

void CLocatorAPI::unload_archive(CLocatorAPI::archive& A)
{
    for (file* entry : m_files->beginning_with({}))
    {
        if (entry->vfs == A.vfs_idx)
            m_files->remove(*entry);
    }
    A.close();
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

void CLocatorAPI::ProcessOne(pcstr path, const _finddata_t& entry)
{
    string_path N;
    xr_strcpy(N, sizeof N, path);
    xr_strcat(N, entry.name);
    xr_fs_strlwr(N);

    bool ignore = ignore_name(N);

    if (ignore)
        return;

    if (entry.attrib & _A_HIDDEN)
        return;

    if (entry.attrib & _A_SUBDIR)
    {
        if (bNoRecurse)
            return;
        if (0 == xr_strcmp(entry.name, "."))
            return;
        if (0 == xr_strcmp(entry.name, ".."))
            return;
        if (path[xr_strlen(path) - 1] != _DELIMITER || path[xr_strlen(path) - 1] != '/')
            xr_strcat(N, DELIMITER);
        Register(N, VFS_STANDARD_FILE, 0, 0, entry.size, entry.size, (u32)entry.time_write);
        Recurse(N);
    }
    else
    {
        if (strext(N) && (0 == strncmp(strext(N), ".db", 3) || 0 == strncmp(strext(N), ".xdb", 4)))
            ProcessArchive(N, entry.size);
        else
            Register(N, VFS_STANDARD_FILE, 0, 0, entry.size, entry.size, (u32)entry.time_write);
    }
}

// we need to check for file existance
// because Unicode file names can
// be interpolated by FindNextFile()

bool ignore_path(pcstr _path)
{
    HANDLE h = CreateFile(_path, 0, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_READONLY | FILE_FLAG_NO_BUFFERING, nullptr);

    if (h != INVALID_HANDLE_VALUE)
    {
        CloseHandle(h);
        return false;
    }
    else
        return true;
}

bool CLocatorAPI::Recurse(pcstr path)
{
    string_path scanPath = { 0 };
    xr_strcpy(scanPath, sizeof scanPath, path);
    xr_strcat(scanPath, ".xrignore");
    struct stat buffer;
    if (!stat(scanPath, &buffer))
        return true;
    xr_strcpy(scanPath, sizeof scanPath, path);
    xr_strcat(scanPath, "*");
    _finddata_t findData;
    convert_path_separators(scanPath);
    intptr_t handle = _findfirst(scanPath, &findData);
    if (handle == -1)
        return false;

    rec_files.reserve(256);
    size_t oldSize = rec_files.size();
    intptr_t done = handle;
    while (done != -1)
    {
        // do nothing
        string1024 fullPath;
        bool ignore = false;
        if (m_Flags.test(flNeedCheck))
        {
            xr_strcpy(fullPath, sizeof fullPath, path);
            xr_strcat(fullPath, findData.name);
            ignore = ignore_name(findData.name) || ignore_path(fullPath);
        }
        else
        {
            ignore = ignore_name(findData.name);
        }
        if (!ignore)
            rec_files.push_back(findData);
        done = _findnext(handle, &findData);
    }
    _findclose(handle);
    size_t newSize = rec_files.size();
    if (newSize > oldSize)
    {
        std::sort(rec_files.begin() + oldSize, rec_files.end(), [](const _finddata_t& x, const _finddata_t& y)
        {
            return xr_strcmp(x.name, y.name) < 0;
        });
        for (size_t i = oldSize; i < newSize; i++) // Don't replace this with range-based for!
            ProcessOne(path, rec_files[i]); // only index-based for can work correctly here
        rec_files.erase(rec_files.begin() + oldSize, rec_files.end());
    }
    // insert self
    if (path[0] != '\0')
        Register(path, VFS_STANDARD_FILE, 0, 0, 0, 0, 0);

    return true;
}

bool file_handle_internal(pcstr file_name, size_t& size, int& file_handle);
void* FileDownload(pcstr file_name, const int& file_handle, size_t& file_size);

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

    string_path full_current_directory;

    _fullpath(full_current_directory, fs_path, sizeof full_current_directory);

    FS_Path* path = xr_new<FS_Path>(full_current_directory, "", "", "", 0);
    m_paths.emplace(xr_strdup("$fs_root$"), path);

    Msg("$fs_root$ = %s", full_current_directory);

    // Only a config named on the command line can be elsewhere: a start without one reads the
    // working folder's fsgame.ltx and behaves as it always did.
    if (fs_name && *fs_name)
    {
        std::error_code error;
        const std::filesystem::path root(full_current_directory), application(Core.ApplicationPath);
        const bool same = std::filesystem::equivalent(root, application, error) ||
            !xr_stricmp(root.lexically_normal().string().c_str(), application.lexically_normal().string().c_str());
        m_fs_config_elsewhere = !same;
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

    int file_handle;
    size_t file_size;
    CHECK_OR_EXIT(file_handle_internal(fs_file_name, file_size, file_handle),
        make_string("Cannot open file \"%s\".\nCheck your working folder.", fs_file_name));

    void* buffer = FileDownload(fs_file_name, file_handle, file_size);
    IReader* result = xr_new<CTempReader>(buffer, file_size, 0);

    return result;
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

            xr_fs_strlwr(root);
            lp_add = cnt >= 4 ? xr_fs_strlwr(add) : nullptr;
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
                const std::filesystem::path relative(root);
                FS_Path* fsRoot = nullptr;
                if (!relative.has_root_name() && !relative.has_root_directory() && get_path("$fs_root$", &fsRoot))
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
        sscanf(overlay + 13, "%1023[^ ]", c_newAppPathRoot);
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

    rec_files.clear();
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

    CloseLog();
}

const CLocatorAPI::file* CLocatorAPI::GetFileDesc(pcstr path)
{
    return find_file(path);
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
    if ((fsType | FSType::Virtual) == FSType::Virtual)
    {
        if (find_file(fn))
            return FileStatus(true, false);
    }
    if ((fsType | FSType::External) == FSType::External)
    {
        struct stat buffer;
        return FileStatus(stat(fn, &buffer) == 0, true);
    }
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

void CLocatorAPI::file_from_disk(IReader*& R, pcstr fname, const file& desc)
{
    if (desc.size_real < 16 * 1024)
    {
        R = xr_new<CFileReader>(fname);
        return;
    }

    R = xr_new<CVirtualFileReader>(fname);
}

void CLocatorAPI::file_from_disk(CStreamReader*& R, pcstr fname, const file& desc)
{
    CFileStreamReader* r = xr_new<CFileStreamReader>();
    r->construct(fname, BIG_FILE_READER_WINDOW_SIZE);
    R = r;
}

void CLocatorAPI::file_from_archive(IReader*& R, pcstr fname, const file& desc)
{
    // Archived one
    archive& A = m_archives[desc.vfs];
    if (A.mappedBase)
    {
        const u8* source = A.mappedBase + desc.ptr;
        if (desc.size_real == desc.size_compressed)
        {
            R = xr_new<CPackReader>(nullptr, const_cast<u8*>(source), desc.size_real);
            return;
        }

        u8* dest = xr_alloc<u8>(desc.size_real);
        const size_t decompressedSize = rtc_decompress(dest, desc.size_real, source, desc.size_compressed);
        R_ASSERT3_CURE(decompressedSize == desc.size_real, "cannot decompress archived file", fname,
        {
            xr_free(dest);
            R = nullptr;
            return;
        });
        R = xr_new<CTempReader>(dest, desc.size_real, 0);
        return;
    }

    size_t start = desc.ptr / dwAllocGranularity * dwAllocGranularity;
    size_t end = (desc.ptr + desc.size_compressed) / dwAllocGranularity;
    if ((desc.ptr + desc.size_compressed) % dwAllocGranularity)
        end += 1;
    end *= dwAllocGranularity;
    if (end > A.size)
        end = A.size;
    const size_t sz = end - start;
    u8* ptr = (u8*)MapViewOfFile(A.hSrcMap, FILE_MAP_READ, 0, start, sz);
    VERIFY3(ptr, "cannot create file mapping on file", fname);

    string1024 temp;
    xr_sprintf(temp, sizeof temp, "%s:%s", A.path.c_str(), fname);

    const auto unmapArchiveView = [&]
    {
        UnmapViewOfFile(ptr);
    };

    size_t ptr_offs = desc.ptr - start;
    if (desc.size_real == desc.size_compressed)
    {
        R = xr_new<CPackReader>(ptr, ptr + ptr_offs, desc.size_real);
        return;
    }

    // Compressed
    u8* dest = xr_alloc<u8>(desc.size_real);
    const size_t decompressedSize = rtc_decompress(dest, desc.size_real, ptr + ptr_offs, desc.size_compressed);
    R_ASSERT3_CURE(decompressedSize == desc.size_real, "cannot decompress archived file", fname,
    {
        xr_free(dest);
        unmapArchiveView();
        R = nullptr;
        return;
    });
    R = xr_new<CTempReader>(dest, desc.size_real, 0);
    unmapArchiveView();
}

void CLocatorAPI::file_from_archive(CStreamReader*& R, pcstr fname, const file& desc)
{
    archive& A = m_archives[desc.vfs];
    R_ASSERT2(desc.size_compressed == desc.size_real,
        make_string("cannot use stream reading for compressed data %s, do not compress data to be streamed", fname));

    R = xr_new<CStreamReader>();
    R->construct(A.hSrcMap, desc.ptr, desc.size_compressed, A.size, BIG_FILE_READER_WINDOW_SIZE);
}

bool CLocatorAPI::check_for_file(pcstr path, pcstr _fname, string_path& fname, const file*& desc)
{
    check_pathes();

    // correct path
    xr_strcpy(fname, _fname);
    xr_fs_strlwr(fname);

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

template <typename T>
T* CLocatorAPI::r_open_impl(pcstr path, pcstr _fname)
{
    const Hitches::Scope work(Hitches::Work::File, _fname);
    T* R = nullptr;
    string_path fname;
    const file* desc = nullptr;

    if (!check_for_file(path, _fname, fname, desc))
        return nullptr;

    // OK, analyse
    if (VFS_STANDARD_FILE == desc->vfs)
    {
        // XMS overlay entries live under a module folder, not at the registered path
        if (pcstr xms_phys = XMS::ResolvePhysical(desc->name))
            xr_strcpy(fname, xms_phys);
        file_from_disk(R, fname, *desc);
    }
    else
        file_from_archive(R, fname, *desc);

    return (R);
}

CStreamReader* CLocatorAPI::rs_open(pcstr path, pcstr _fname) { return r_open_impl<CStreamReader>(path, _fname); }
IReader* CLocatorAPI::r_open(pcstr path, pcstr _fname) { return r_open_impl<IReader>(path, _fname); }

void CLocatorAPI::r_close(IReader*& fs)
{
    xr_delete(fs);
}

void CLocatorAPI::r_close(CStreamReader*& fs)
{
    fs->close();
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
    xr_fs_strlwr(fname); //,".$");

    if (path && path[0])
        update_path(fname, path, fname);
    if (xms_deny_write(fname))
        return nullptr;
    CFileWriter* W = xr_new<CFileWriter>(fname, false);
    return W;
}

IWriter* CLocatorAPI::w_open_ex(pcstr path, pcstr _fname)
{
    string_path fname;
    xr_strcpy(fname, _fname);
    xr_fs_strlwr(fname); //,".$");

    if (path && path[0])
        update_path(fname, path, fname);
    if (xms_deny_write(fname))
        return nullptr;
    CFileWriter* W = xr_new<CFileWriter>(fname, true);
    return W;
}

void CLocatorAPI::w_close(IWriter*& S)
{
    if (S)
    {
        R_ASSERT(S->fName.size());
        string_path fname;
        xr_strcpy(fname, sizeof fname, S->fName.c_str());
        bool bReg = S->valid();
        xr_delete(S);

        if (bReg)
        {
            struct _stat st;
            _stat(fname, &st);
            Register(fname, VFS_STANDARD_FILE, 0, 0, st.st_size, st.st_size, (u32)st.st_mtime);
        }
    }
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

    if (!find_file(fpath))
        return true;

    xr_vector<file*> folders;
    for (file* entry : m_files->beginning_with(fpath))
    {
        if (entry->name[xr_strlen(entry->name) - 1] == _DELIMITER)
        {
            folders.push_back(entry);
            continue;
        }
        if (!remove_files)
            return false;
        xr_unlink(entry->name);
        m_files->remove(*entry);
    }
    // A folder comes before what is in it, so the last ones are the deepest.
    for (file* folder : folders | std::views::reverse)
    {
        _rmdir(folder->name);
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
        xr_unlink(entry->name);
        m_files->remove(*entry);
    }
}

void CLocatorAPI::file_copy(pcstr src, pcstr dest)
{
    if (exist(src))
    {
        IReader* S = r_open(src);
        if (S)
        {
            IWriter* D = w_open(dest);
            if (D)
            {
                D->w(S->pointer(), S->length());
                w_close(D);
            }
            r_close(S);
        }
    }
}

void CLocatorAPI::file_rename(pcstr src, pcstr dest, bool overwrite)
{
    if (!xr_stricmp(src, dest))
        return;

    if (file* source = find_file(src))
    {
        if (find_file(dest) && !overwrite)
            return;

        VerifyPath(dest);
        pstr conv_src = xr_strdup(src);
        pstr conv_dest = xr_strdup(dest);
        convert_path_separators(conv_src);
        convert_path_separators(conv_dest);

        const DWORD flags = MOVEFILE_WRITE_THROUGH | (overwrite ? MOVEFILE_REPLACE_EXISTING : 0);
        const bool renamed = MoveFileExA(conv_src, conv_dest, flags) != FALSE;
        xr_free(conv_src);
        xr_free(conv_dest);

        if (!renamed)
            return;

        string_path new_name;
        xr_strcpy(new_name, dest);
        file renamed_file = *source;
        renamed_file.name = xr_fs_strlwr(new_name);
        m_files->remove(*source);
        bool added = false;
        m_files->add(renamed_file, added);
        m_files_added.fetch_add(1, std::memory_order_relaxed);
    }
}

int CLocatorAPI::file_length(pcstr src)
{
    if (const file* known = find_file(src))
        return known->size_real;
    struct stat buffer;
    if (stat(src, &buffer) != -1)
        return buffer.st_size;
    return -1;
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

    // set file
    _utimbuf tm;
    tm.actime = age;
    tm.modtime = age;
    int res = _utime(nm, &tm);
    if (0 != res)
    {
        string1024 error;
        xr_strerror(errno, error, sizeof(error));
        Msg("! Can't set file age: '%s'. Error: '%s'", nm, error);
    }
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

bool CLocatorAPI::can_write_to_folder(pcstr path)
{
    if (path && path[0])
    {
        string_path temp;
        pcstr fn = "$!#%TEMP%#!$.$$$";
        strconcat(sizeof temp, temp, path, path[xr_strlen(path) - 1] != _DELIMITER ? DELIMITER : "", fn);
        FILE* hf = fopen(temp, "wb");
        if (!hf)
            return false;
        fclose(hf);
        xr_unlink(temp);
        return true;
    }
    return false;
}

bool CLocatorAPI::can_write_to_alias(pcstr path)
{
    string_path temp;
    update_path(temp, path, "");
    return can_write_to_folder(temp);
}

bool CLocatorAPI::can_modify_file(pcstr fname)
{
    FILE* hf = fopen(fname, "r+b");
    if (hf)
    {
        fclose(hf);
        return true;
    }
    else
    {
        return false;
    }
}

bool CLocatorAPI::can_modify_file(pcstr path, pcstr name)
{
    string_path temp;
    update_path(temp, path, name);
    return can_modify_file(temp);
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
