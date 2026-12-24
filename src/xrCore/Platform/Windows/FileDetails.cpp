// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/FileDetails.h"
#include "xrCore/Platform/File.h"

#include <cerrno>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/locking.h>
#include <sys/stat.h>
#include <sys/utime.h>

namespace Platform
{
namespace
{
std::error_code last_error() { return {errno, std::generic_category()}; }
} // namespace

std::expected<FileDetails, std::error_code> file_details(pcstr path, const bool of_link)
{
    using std::filesystem::file_type;
    const std::filesystem::path name = native_path(path);
    std::error_code error;
    if (of_link && std::filesystem::is_symlink(name, error))
        return FileDetails{.type = file_type::symlink};

    struct _stat64 info;
    if (_wstat64(name.c_str(), &info))
        return std::unexpected(last_error());
    const file_type type = info.st_mode & _S_IFDIR ? file_type::directory :
        info.st_mode & _S_IFREG                    ? file_type::regular :
        info.st_mode & _S_IFCHR                    ? file_type::character :
                                                     file_type::unknown;
    // (The library states the owner's alone; they are everybody's.)
    const u32 owners = (info.st_mode & (_S_IREAD | _S_IWRITE | _S_IEXEC)) >> 6;
    return FileDetails{type, owners << 6 | owners << 3 | owners, info.st_dev, info.st_ino, static_cast<u64>(info.st_nlink),
        static_cast<u64>(info.st_uid), static_cast<u64>(info.st_gid), info.st_rdev, info.st_atime, info.st_mtime, info.st_ctime,
        static_cast<u64>(info.st_size)};
}

std::error_code set_times(pcstr path, const s64 accessed, const s64 modified)
{
    __utimbuf64 times{accessed, modified};
    return _wutime64(native_path(path).c_str(), &times) ? last_error() : std::error_code{};
}

std::error_code lock_part(std::FILE* file, const PartLock lock, const s64 begin, s64 length)
{
    if (!length)
    {
        _fseeki64(file, 0, SEEK_END);
        length = _ftelli64(file);
    }
    _fseeki64(file, begin, SEEK_SET);
    // (The system has no shared lock that does not wait.)
    return _locking(_fileno(file), lock == PartLock::None ? _LK_UNLCK : _LK_NBLCK, static_cast<long>(length)) ? last_error() :
                                                                                                               std::error_code{};
}

std::expected<bool, std::error_code> set_text_mode(std::FILE* file, const bool text)
{
    const int before = _setmode(_fileno(file), text ? _O_TEXT : _O_BINARY);
    if (before == -1)
        return std::unexpected(last_error());
    return (before & _O_TEXT) != 0;
}

std::expected<std::FILE*, std::error_code> open_alone(pcstr path)
{
    if (std::FILE* const file = _wfsopen(native_path(path).c_str(), L"wbN", _SH_DENYRW))
        return file;
    return std::unexpected(last_error());
}
} // namespace Platform
