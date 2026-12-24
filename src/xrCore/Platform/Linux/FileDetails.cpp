// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/FileDetails.h"
#include "xrCore/Platform/File.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace Platform
{
namespace
{
std::error_code last_error() { return {errno, std::generic_category()}; }

std::filesystem::file_type type_of(const mode_t mode)
{
    using std::filesystem::file_type;
    switch (mode & S_IFMT)
    {
    case S_IFREG: return file_type::regular;
    case S_IFDIR: return file_type::directory;
    case S_IFLNK: return file_type::symlink;
    case S_IFSOCK: return file_type::socket;
    case S_IFIFO: return file_type::fifo;
    case S_IFCHR: return file_type::character;
    case S_IFBLK: return file_type::block;
    }
    return file_type::unknown;
}
} // namespace

std::expected<FileDetails, std::error_code> file_details(pcstr path, const bool of_link)
{
    struct stat info;
    if ((of_link ? lstat : stat)(native_path(path).c_str(), &info))
        return std::unexpected(last_error());
    return FileDetails{type_of(info.st_mode), info.st_mode & 0777, info.st_dev, info.st_ino, info.st_nlink, info.st_uid, info.st_gid,
        info.st_rdev, info.st_atim.tv_sec, info.st_mtim.tv_sec, info.st_ctim.tv_sec, static_cast<u64>(info.st_size)};
}

std::error_code set_times(pcstr path, const s64 accessed, const s64 modified)
{
    const timespec times[] = {{accessed, 0}, {modified, 0}};
    return utimensat(AT_FDCWD, native_path(path).c_str(), times, 0) ? last_error() : std::error_code{};
}

std::error_code lock_part(std::FILE* file, const PartLock lock, const s64 begin, const s64 length)
{
    struct flock part{};
    part.l_type = lock == PartLock::None ? F_UNLCK : lock == PartLock::Shared ? F_RDLCK : F_WRLCK;
    part.l_whence = SEEK_SET;
    part.l_start = begin;
    part.l_len = length;
    return fcntl(fileno(file), F_SETLK, &part) == -1 ? last_error() : std::error_code{};
}

std::expected<bool, std::error_code> set_text_mode(std::FILE*, bool) { return false; }

std::expected<std::FILE*, std::error_code> open_alone(pcstr path)
{
    const int handle = open(native_path(path).c_str(), O_CREAT | O_WRONLY | O_CLOEXEC, 0666);
    if (handle == -1)
        return std::unexpected(last_error());
    if (!flock(handle, LOCK_EX | LOCK_NB))
        if (std::FILE* const file = fdopen(handle, "wb"))
            return file;
    const std::error_code error = last_error();
    close(handle);
    return std::unexpected(error);
}
} // namespace Platform
