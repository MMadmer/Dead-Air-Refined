// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrContentSync/Platform/Files.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <utility>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ContentFiles
{
namespace
{
// Calls until all of it is through: a call may take less than it is given, and a signal may cut it short.
template <typename Call>
bool whole(const std::size_t size, const Call& call)
{
    for (std::size_t at = 0; at < size;)
    {
        const ssize_t done = call(at, size - at);
        if (done < 0 && errno == EINTR)
            continue;
        if (done <= 0)
            return false;
        at += static_cast<std::size_t>(done);
    }
    return true;
}

int number_of(const std::intptr_t handle) { return static_cast<int>(handle); }
} // namespace

Mapping::Mapping(const std::filesystem::path& path)
{
    const int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0)
        return;
    struct stat about{};
    if (!fstat(file, &about) && S_ISREG(about.st_mode))
    {
        m_size = static_cast<std::uint64_t>(about.st_size);
        void* const data = m_size ? mmap(nullptr, m_size, PROT_READ, MAP_PRIVATE, file, 0) : nullptr;
        m_open = data != MAP_FAILED;
        if (m_open && m_size)
        {
            m_data = static_cast<const std::uint8_t*>(data);
            madvise(data, m_size, MADV_SEQUENTIAL);
        }
    }
    close(file);
}

Mapping::~Mapping()
{
    if (m_data)
        munmap(const_cast<std::uint8_t*>(m_data), m_size);
}

File::File(const std::filesystem::path& path, const Open how)
    : m_handle(open(path.c_str(), O_CLOEXEC | (how == Open::Read ? O_RDONLY : how == Open::Create ? O_WRONLY | O_CREAT | O_TRUNC : O_WRONLY), 0644))
{
}

File::File(File&& other) noexcept : m_handle(std::exchange(other.m_handle, Closed)) {}

File& File::operator=(File&& other) noexcept
{
    std::swap(m_handle, other.m_handle);
    return *this;
}

void File::Close()
{
    if (m_handle != Closed)
        close(number_of(std::exchange(m_handle, Closed)));
}

bool File::Read(void* const data, const std::size_t size)
{
    return whole(size, [&](const std::size_t at, const std::size_t left) { return read(number_of(m_handle), static_cast<std::uint8_t*>(data) + at, left); });
}

bool File::Write(const void* const data, const std::size_t size)
{
    return whole(size,
        [&](const std::size_t at, const std::size_t left) { return write(number_of(m_handle), static_cast<const std::uint8_t*>(data) + at, left); });
}

bool File::Seek(const std::uint64_t offset) { return lseek(number_of(m_handle), static_cast<off_t>(offset), SEEK_SET) >= 0; }

bool File::Cut()
{
    const off_t here = lseek(number_of(m_handle), 0, SEEK_CUR);
    return here >= 0 && !ftruncate(number_of(m_handle), here);
}

bool File::Flush() { return !fsync(number_of(m_handle)); }

bool MoveOver(const std::filesystem::path& from, const std::filesystem::path& to)
{
    if (rename(from.c_str(), to.c_str()))
        return false;
    // The name is the folder's: a disk that does not know it yet forgets it with the power.
    const std::filesystem::path folder = to.parent_path();
    if (const int opened = open(folder.empty() ? "." : folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); opened >= 0)
    {
        fsync(opened);
        close(opened);
    }
    return true;
}

bool Busy() { return false; }

bool SameVolume(const std::filesystem::path& left, const std::filesystem::path& right)
{
    struct stat a{};
    struct stat b{};
    return !stat(left.c_str(), &a) && !stat(right.c_str(), &b) && a.st_dev == b.st_dev;
}

std::string LastError()
{
    const int code = errno;
    return code ? " (" + std::string(std::strerror(code)) + ")" : std::string{};
}

std::string Key(const std::string_view path) { return std::string(path); }

std::string Variable(const char* const name)
{
    const char* const value = std::getenv(name);
    return value ? value : "";
}
} // namespace ContentFiles
