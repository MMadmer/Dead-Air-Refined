// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/File.h"

#include "Names.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Platform
{
namespace
{
class FileHandle
{
public:
    explicit FileHandle(const int handle) : m_handle(handle) {}
    ~FileHandle()
    {
        if (*this)
            close(m_handle);
    }
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;

    explicit operator bool() const { return m_handle >= 0; }
    operator int() const { return m_handle; }

private:
    int m_handle;
};

std::error_code last_error() { return {errno, std::system_category()}; }

FileInfo told(const struct stat& info)
{
    return {static_cast<u64>(info.st_size), info.st_mtim.tv_sec, S_ISDIR(info.st_mode)};
}

template <typename Visitor>
void visit(const std::string& folder, Visitor&& visitor)
{
    DIR* const search = opendir(folder.empty() ? "." : folder.c_str());
    if (!search)
        return;
    while (const dirent* const entry = readdir(search))
        if (std::strcmp(entry->d_name, ".") != 0 && std::strcmp(entry->d_name, "..") != 0)
            visitor(entry->d_name, dirfd(search));
    closedir(search);
}

void remove_tree(const std::string& path)
{
    struct stat info;
    if (lstat(path.c_str(), &info))
        return;
    if (!S_ISDIR(info.st_mode))
    {
        unlink(path.c_str());
        return;
    }
    // A folder that is read only lets nothing out.
    if ((info.st_mode & S_IRWXU) != S_IRWXU)
        chmod(path.c_str(), info.st_mode | S_IRWXU);
    visit(path, [&](const pcstr name, int) { remove_tree(path + '/' + name); });
    rmdir(path.c_str());
}

bool holds(const std::string& name, const std::span<const Bytes> parts)
{
    const FileHandle file(open(name.c_str(), O_RDONLY | O_CLOEXEC));
    size_t size = 0;
    for (const Bytes part : parts)
        size += part.size();
    struct stat info;
    if (!file || fstat(file, &info) || !S_ISREG(info.st_mode) || static_cast<size_t>(info.st_size) != size)
        return false;
    std::vector<u8> block(std::min<size_t>(size, 64 * 1024));
    for (Bytes left : parts)
    {
        while (!left.empty())
        {
            const ssize_t got = read(file, block.data(), std::min(left.size(), block.size()));
            if (got <= 0 || std::memcmp(block.data(), left.data(), got) != 0)
                return false;
            left = left.subspan(got);
        }
    }
    return true;
}

bool write_all(const int file, const std::span<const Bytes> parts, const bool durable)
{
    for (Bytes left : parts)
    {
        while (!left.empty())
        {
            const ssize_t written = write(file, left.data(), left.size());
            if (written < 0 && errno != EINTR)
                return false;
            left = left.subspan(std::max<ssize_t>(written, 0));
        }
    }
    return !durable || !fsync(file);
}

// The draft of a file, held from its first byte to its last name, so that two writers of one file follow each other.
int open_draft(const std::string& draft)
{
    for (;;)
    {
        const int file = open(draft.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0666);
        if (file < 0)
            return file;
        // The one who held it before may have given it its last name by now.
        struct stat mine, named;
        errno = 0;
        if (!flock(file, LOCK_EX) && !fstat(file, &mine) && !stat(draft.c_str(), &named) && mine.st_ino == named.st_ino &&
            mine.st_dev == named.st_dev && !ftruncate(file, 0))
            return file;
        const int error = errno;
        close(file);
        if (error != ENOENT && error != EINTR && error != 0)
        {
            errno = error;
            return -1;
        }
    }
}
} // namespace

std::optional<FileInfo> file_info(pcstr path)
{
    struct stat info;
    return stat(name_on_disk(path).c_str(), &info) ? std::nullopt : std::optional(told(info));
}

bool name_exists(pcstr path)
{
    struct stat info;
    return !lstat(name_on_disk(path).c_str(), &info) || (errno != ENOENT && errno != ENOTDIR);
}

std::filesystem::path native_path(pcstr path) { return name_on_disk(path); }
std::string engine_name(const std::filesystem::path& path) { return name_of_engine(path.native()).value_or(""); }

std::vector<FolderEntry> folder_entries(pcstr folder)
{
    std::vector<FolderEntry> entries;
    visit(name_on_disk(folder), [&](const pcstr name, const int in) {
        auto said = name_of_engine(name);
        struct stat info;
        if (!said || (fstatat(in, name, &info, 0) && fstatat(in, name, &info, AT_SYMLINK_NOFOLLOW)))
            return;
        const FileInfo there = told(info);
        entries.push_back({std::move(*said), there.folder ? 0 : there.size, there.modified, there.folder, *name == '.'});
    });
    std::ranges::sort(entries, name_before, &FolderEntry::name);
    return entries;
}

bool set_apart(const std::filesystem::path& path)
{
    std::error_code error;
    return path.filename().native().starts_with('.') || std::filesystem::is_symlink(path, error);
}

bool make_folder(pcstr path)
{
    const std::string name = name_on_disk(path);
    struct stat info;
    return !mkdir(name.c_str(), 0777) || (!stat(name.c_str(), &info) && S_ISDIR(info.st_mode));
}

bool remove_file(pcstr path) { return !unlink(name_on_disk(path).c_str()); }
bool remove_empty_folder(pcstr path) { return !rmdir(name_on_disk(path).c_str()); }

void remove_folder(pcstr path)
{
    std::string name = name_on_disk(path);
    while (name.size() > 1 && name.back() == '/')
        name.pop_back();
    remove_tree(name);
}

std::error_code rename(pcstr from, pcstr to, const bool replace)
{
    const std::string old = name_on_disk(from), given = name_on_disk(to);
    if (replace)
        return ::rename(old.c_str(), given.c_str()) ? last_error() : std::error_code{};
    if (!renameat2(AT_FDCWD, old.c_str(), AT_FDCWD, given.c_str(), RENAME_NOREPLACE))
        return {};
    if (errno != EINVAL && errno != ENOSYS)
        return last_error();
    // A disk that cannot refuse a name that is taken (a network, a disk of Windows).
    struct stat info;
    if (!lstat(given.c_str(), &info))
        return std::make_error_code(std::errc::file_exists);
    return ::rename(old.c_str(), given.c_str()) ? last_error() : std::error_code{};
}

std::error_code set_modified(pcstr path, const s64 seconds)
{
    const timespec times[] = {{0, UTIME_OMIT}, {seconds, 0}};
    return utimensat(AT_FDCWD, name_on_disk(path).c_str(), times, 0) ? last_error() : std::error_code{};
}

std::string full_path(pcstr path)
{
    std::string_view given = path;
    std::string whole;
    if (!given.starts_with('\\') && !given.starts_with('/'))
    {
        char here[PATH_MAX];
        if (const pcstr folder = getcwd(here, sizeof(here)))
            whole = name_of_engine(folder).value_or("");
        if (whole.empty())
            return {};
        if (whole.back() == '\\')
            whole.pop_back();
    }
    while (!given.empty())
    {
        const size_t end = std::min(given.find_first_of("\\/"), given.size());
        const std::string_view part = given.substr(0, end);
        given.remove_prefix(std::min(end + 1, given.size()));
        if (part == "..")
            whole.resize(whole.empty() ? 0 : whole.rfind('\\'));
        else if (!part.empty() && part != ".")
            (whole += '\\') += part;
    }
    const std::string_view said = path;
    if (whole.empty() || said.ends_with('\\') || said.ends_with('/'))
        whole += '\\';
    return whole;
}

size_t root_length(const std::string_view full) { return full.starts_with('\\') ? 1 : 0; }

std::string real_path(pcstr path)
{
    char* const real = realpath(name_on_disk(path).c_str(), nullptr);
    const std::string said = real ? name_of_engine(real).value_or("") : "";
    std::free(real);
    return said;
}

std::FILE* open_file(pcstr path, pcstr mode)
{
    const std::string name = name_on_disk(path);
    std::FILE* const file = std::fopen(name.c_str(), (std::string(mode) + 'e').c_str());
    struct stat info;
    if (!file || (!fstat(fileno(file), &info) && !S_ISDIR(info.st_mode)))
        return file;
    std::fclose(file); // a folder opens like a file
    return nullptr;
}

std::optional<u64> file_size(std::FILE* file)
{
    struct stat info;
    return fstat(fileno(file), &info) ? std::nullopt : std::optional(static_cast<u64>(info.st_size));
}

bool seek_file(std::FILE* file, const u64 position) { return !fseeko(file, static_cast<off_t>(position), SEEK_SET); }
u64 tell_file(std::FILE* file) { return static_cast<u64>(std::max<off_t>(ftello(file), 0)); }
bool flush_file(std::FILE* file) { return !std::fflush(file) && !fsync(fileno(file)); }

FileMapping::FileMapping(pcstr path)
{
    const FileHandle file(open(name_on_disk(path).c_str(), O_RDONLY | O_CLOEXEC));
    struct stat info;
    if (!file || fstat(file, &info) || !S_ISREG(info.st_mode))
        return;
    if (info.st_size)
    {
        void* const data = mmap(nullptr, info.st_size, PROT_READ, MAP_PRIVATE, file, 0);
        if (data == MAP_FAILED)
            return;
        m_data = static_cast<const u8*>(data);
    }
    m_size = static_cast<size_t>(info.st_size);
    m_open = true;
}

FileMapping::~FileMapping()
{
    if (m_data)
        munmap(const_cast<u8*>(m_data), m_size);
}

std::error_code replace_file(const std::filesystem::path& path, const std::span<const Bytes> parts, const bool durable)
{
    const std::string& name = path.native();
    if (holds(name, parts))
        return {};

    const std::string draft = name + ".tmp";
    int opened = open_draft(draft);
    if (opened < 0)
    {
        if (errno != ENOENT)
            return last_error();
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error)
            return error;
        opened = open_draft(draft);
        if (opened < 0)
            return last_error();
    }
    const FileHandle file(opened);

    std::error_code error;
    if (write_all(file, parts, durable) && !::rename(draft.c_str(), name.c_str()))
    {
        if (durable)
        {
            const FileHandle folder(open(path.has_parent_path() ? path.parent_path().c_str() : ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
            if (folder)
                fsync(folder);
        }
        return {};
    }
    error = last_error();
    unlink(draft.c_str());
    return error;
}

namespace
{
void advise(const Bytes part, const int advice)
{
    const uintptr_t page = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE)), at = reinterpret_cast<uintptr_t>(part.data());
    const uintptr_t first = at / page * page;
    madvise(reinterpret_cast<void*>(first), at + part.size() - first, advice);
}
} // namespace

void fetch_mapped_pages(const std::span<const Bytes> parts)
{
    for (const Bytes part : parts)
        advise(part, MADV_WILLNEED);
}

// The first ones to go when memory is wanted. (Not MADV_DONTNEED: it empties what may lie at the addresses by now.)
void forget_mapped_pages(const u8* data, const size_t size) { advise({data, size}, MADV_COLD); }

void forget_cached_file(pcstr path)
{
    if (const FileHandle file(open(name_on_disk(path).c_str(), O_RDONLY | O_CLOEXEC)); file)
        posix_fadvise(file, 0, 0, POSIX_FADV_DONTNEED);
}

bool flush_to_disk(pcstr path)
{
    const FileHandle file(open(name_on_disk(path).c_str(), O_RDONLY | O_CLOEXEC));
    return file && !fsync(file);
}
} // namespace Platform
