#pragma once

#include <atomic>
#include <initializer_list>
#include <mutex>

#include "Common/Util.hpp"
#include "LocatorAPI_defs.h"
#include "xrCommon/xr_map.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrCommon/xr_smart_pointers.h"
#include "xrCommon/predicates.h"
#include "Common/Noncopyable.hpp"
#include "Platform/File.h"

enum class FSType
{
    Virtual = 1,
    External = 2,
    Any = Virtual | External,
};

IMPLEMENT_ENUM_FLAG_OPERATORS(FSType, int);

class FileStatus
{
public:
    bool Exists;
    bool External; // File can be accessed only as external

    FileStatus(bool exists, bool external)
        : Exists(exists), External(external) {}

    operator bool() const { return Exists; }
};

class CLocatorAPI : Noncopyable
{
    friend class FS_Path;

public:
    // IMPORTNT: don't replace u32 with size_t for this struct
    // (Letter A in the first word is forgotten intentionally,
    //  size_t will blow up the engine compatibility with it's resources)
    struct file
    {
        pcstr name; // low-case name
        size_t vfs; // 0xffffffff - standart file
        u32 crc; // contents CRC
        u32 ptr; // pointer inside vfs
        u32 size_real; //
        u32 size_compressed; // if (size_real==size_compressed) - uncompressed
        u32 modif; // for editor
        // When the entry was registered last: of two names, the later one comes from the source mounted later
        u32 order{};
    };

    static constexpr size_t ON_DISK = size_t(-1); // file::vfs of what lies in no archive

    struct archive
    {
        size_t size = 0;
        size_t vfs_idx = size_t(-1);
        shared_str path;
        u32 modif = 0;
        Platform::FileMapping file; // open while its files can be read
        CInifile* header = nullptr;

        archive() = default;
        void open();
        void close();
    };

    // IMPORTNT: don't replace u32 with size_t for this struct
    // (Letter A in the first word is forgotten intentionally,
    //  size_t will blow up the engine compatibility with it's resources)
    struct archive_file_header
    {
        u16  size; // size of following members:
        u32  size_real;
        u32  size_compr;
        u32  crc;
        //char name[]; // there's a string with variable size between crc and ptr
        string_path name; // but we use fixed-size string for simplicity
        u32  ptr;

        // Used in file name string size calculation
        static constexpr auto ELEMENTS_SIZE = sizeof(size_real) + sizeof(size_compr) + sizeof(crc) + sizeof(ptr);

        archive_file_header(IReader& reader);
        archive_file_header(IWriter& writer, pcstr file_name, u32 real_size, u32 compressed_size, u32 crc_sum, u32 pointer);
    };

    using archives_vec = xr_vector<archive>;
    archives_vec m_archives;
    void LoadArchive(archive& A, pcstr entrypoint = nullptr);

private:
    using PathMap = xr_map<pcstr, FS_Path*, pred_str>;
    PathMap m_paths;

    class FileIndex;

    int m_iLockRescan;
    void check_pathes();

    xr_unique_ptr<FileIndex> m_files;
    u32 m_registered{};
    bool bNoRecurse{ true };

    const file* RegisterExternal(pcstr name);
    const file* Register(pcstr name, size_t vfs, u32 crc, u32 ptr, u32 size_real, u32 size_compressed, u32 modif);
    // `size` is what the directory scan reported, threaded through so the content gate can
    // refuse a truncated bundle before the file is opened and mapped.
    void ProcessArchive(pcstr path, size_t size);
    void ProcessOne(pcstr path, const Platform::FolderEntry& entry);
    bool Recurse(pcstr path);

    file* find_file(pcstr name);

    // What the layouts and the scripts of a later source stand over, by their full names, the lowest first.
    void cover(const file& replaced, const file& by);
    mutable std::mutex m_covered_lock;
    xr_unordered_map<xr_string, xr_vector<file>> m_covered;

public:
    enum : u32
    {
        flNeedRescan = (1 << 0),
        flReady = (1 << 2),
    };
    Flags32 m_Flags;
    std::atomic<u32> dwOpenCounter;

    // Grows whenever a file name the file system did not know appears: a cache of missing files is good while it
    // stays the same.
    u32 files_added() const { return m_files_added.load(std::memory_order_relaxed); }

    // Grows whenever the files under $game_config$ may be others: an archive is mounted or let go of, or their folder is
    // read again. What was made of them is good while it stays the same.
    u32 configs_mounted() const { return m_configs_mounted.load(std::memory_order_relaxed); }

private:
    std::atomic<u32> m_files_added{0};
    std::atomic<u32> m_configs_mounted{0};

public:
    // Where the bytes of a file lie.
    struct Place
    {
        Platform::Bytes archived; // in an archive, whose mapping stays until the file system goes
        bool packed{}; // and there not as r_open gives them
        pcstr on_disk{}; // the path of its own file, or none
    };
    // Of a file by the name r_open takes; one the file system does not know is looked for on the disk. From any thread.
    [[nodiscard]] Place place_of(pcstr name) const;

private:
    [[nodiscard]] Place place_of(const file& desc) const;
    IReader* file_from_disk(pcstr fname, const file& desc);
    IReader* file_from_archive(pcstr fname, const file& desc);

    bool check_for_file(pcstr path, pcstr _fname, string_path& fname, const file*& desc);

    void setup_fs_path(pcstr fs_name, string_path& fs_path);
    void setup_fs_path(pcstr fs_name);
    IReader* setup_fs_ltx(pcstr fs_name);

public:
    CLocatorAPI();
    ~CLocatorAPI();
    void _initialize(pcstr fs_name = nullptr);
    void _destroy();
    // The level is loaded: gigabytes of the archives read for it leave the process's working set.
    void forget_archive_pages() const;
    // Every archive's index is kept in a file of the folder: those of archives that are gone are deleted.
    static void delete_orphan_indices(pcstr folder);

    IReader* r_open(pcstr initial, pcstr N);
    IReader* r_open(pcstr N) { return r_open(nullptr, N); }

    // Whose a file is: the archives tell it by their names, of a file on the disk nothing does.
    enum class Source : u8
    {
        Game,
        Port,
        Mod,
        Disk,
    };
    Source source_of(const file& version) const;
    // The archives of one name before the dot are one set, "textures" of textures.xdb0 and .xdb1; a loose file is of none.
    std::string_view set_of(const file& version) const;

    // Every version of a layout, a script or system.ltx the sources hold, the one the game reads last. None of any other file.
    xr_vector<file> versions(pcstr full_name) const;
    IReader* r_open(const file& version);
    void r_close(IReader*& S);

    IWriter* w_open(pcstr initial, pcstr N);
    IWriter* w_open(pcstr N) { return w_open(nullptr, N); }
    void w_close(IWriter*& S);
    // Puts a file of these bytes in the place of `path` in one step (Platform::replace_file): what a small file the
    // engine keeps is written with. The log says why when it could not.
    bool replace_file(pcstr path, const void* data, size_t size, bool durable);
    // For registered files only
    const file* GetFileDesc(pcstr path);
    // The checksum of what the file holds: an archive keeps it, a loose file is read for it. 0: there is no such file.
    u32 ContentChecksum(pcstr path);

    // XMS overlay: registers a virtual path whose bytes live elsewhere on disk
    // (XMS::ResolvePhysical supplies the real location on open).
    const file* xms_register(pcstr vpath, u32 size, u32 modif);

    FileStatus exist(pcstr N, FSType fsType = FSType::Virtual);
    FileStatus exist(pcstr path, pcstr name, FSType fsType = FSType::Virtual);
    FileStatus exist(string_path& fn, pcstr path, pcstr name, FSType fsType = FSType::Virtual);
    FileStatus exist(string_path& fn, pcstr path, pcstr name, pcstr ext, FSType fsType = FSType::Virtual);
    // The one of `name` + each extension that the file system registered last (a later archive, a loose file, a
    // module): two containers of one picture replace each other as two files of one name do.
    FileStatus exist_newest(string_path& fn, pcstr path, pcstr name, std::initializer_list<pcstr> extensions,
        FSType fsType = FSType::Virtual);

    bool dir_delete(pcstr path, pcstr nm, bool remove_files);
    bool dir_delete(pcstr full_path, bool remove_files) { return dir_delete(nullptr, full_path, remove_files); }
    void file_delete(pcstr path, pcstr nm);
    void file_delete(pcstr full_path) { file_delete(nullptr, full_path); }
    // The copy is of now, also where a file of the same bytes lay.
    void file_copy(pcstr src, pcstr dest);
    // False when the file has not got the name, with the reason in the log when it is the disk's.
    bool file_rename(pcstr src, pcstr dest, bool overwrite = true);
    int file_length(pcstr src);

    u32 get_file_age(pcstr nm);
    void set_file_age(pcstr nm, u32 age);

    xr_vector<pstr>* file_list_open(pcstr initial, pcstr folder, u32 flags = FS_ListFiles);
    xr_vector<pstr>* file_list_open(pcstr path, u32 flags = FS_ListFiles);
    void file_list_close(xr_vector<pstr>*& lst);

    bool path_exist(pcstr path);
    FS_Path* get_path(pcstr path);
    bool get_path(pcstr path, FS_Path** outPath);
    FS_Path* append_path(pcstr path_alias, pcstr root, pcstr add, bool recursive);
    pcstr update_path(string_path& dest, pcstr initial, pcstr src, bool crashOnNotFound = true);

    size_t file_list(FS_FileSet& dest, pcstr path, u32 flags = FS_ListFiles, pcstr mask = nullptr);
    // The whole names of everything that begins with `prefix`, a path in lower case, in the order of their bytes. A name
    // stays where it is for as long as the program runs. Any thread may ask.
    xr_vector<pcstr> names_beginning_with(pcstr prefix);

    void unload_archive(archive& A);

    void rescan_path(pcstr full_path, bool bRecurse);
    // editor functions
    void rescan_pathes();
    void lock_rescan();
    void unlock_rescan();

    // Started with `-fsltx` naming a config outside the application folder: such a run keeps
    // everything it writes under that config's roots and leaves the installation as it is.
    bool fs_config_elsewhere() const { return m_fs_config_elsewhere; }

private:
    bool m_fs_config_elsewhere{};
};

extern xr_unique_ptr<CLocatorAPI> xr_FS;
#define FS (*xr_FS)
