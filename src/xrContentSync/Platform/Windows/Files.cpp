// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrContentSync/Platform/Files.h"

#include "xrNet/Text.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include <windows.h>

namespace ContentFiles
{
namespace
{
// (One call takes less than 4 GB.)
constexpr std::size_t Portion = std::size_t{1} << 30;

HANDLE handle_of(const std::intptr_t handle) { return reinterpret_cast<HANDLE>(handle); }
} // namespace

Mapping::Mapping(const std::filesystem::path& path)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    if (LARGE_INTEGER length{}; GetFileSizeEx(file, &length))
    {
        m_size = static_cast<std::uint64_t>(length.QuadPart);
        if (!m_size)
            m_open = true;
        else if (const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr))
        {
            m_data = static_cast<const std::uint8_t*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
            m_open = m_data != nullptr;
            CloseHandle(mapping); // the view keeps both
        }
    }
    CloseHandle(file);
}

Mapping::~Mapping()
{
    if (m_data)
        UnmapViewOfFile(m_data);
}

File::File(const std::filesystem::path& path, const Open how)
    : m_handle(reinterpret_cast<std::intptr_t>(CreateFileW(path.c_str(), how == Open::Read ? GENERIC_READ : GENERIC_WRITE,
          how == Open::Read ? FILE_SHARE_READ | FILE_SHARE_DELETE : FILE_SHARE_READ, nullptr,
          how == Open::Create ? CREATE_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)))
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
        CloseHandle(handle_of(std::exchange(m_handle, Closed)));
}

bool File::Read(void* const data, const std::size_t size)
{
    for (std::size_t at = 0; at < size;)
    {
        DWORD read = 0;
        if (!ReadFile(handle_of(m_handle), static_cast<std::uint8_t*>(data) + at,
                static_cast<DWORD>(std::min(size - at, Portion)), &read, nullptr) || !read)
            return false;
        at += read;
    }
    return true;
}

bool File::Write(const void* const data, const std::size_t size)
{
    for (std::size_t at = 0; at < size;)
    {
        DWORD written = 0;
        if (!WriteFile(handle_of(m_handle), static_cast<const std::uint8_t*>(data) + at,
                static_cast<DWORD>(std::min(size - at, Portion)), &written, nullptr) || !written)
            return false;
        at += written;
    }
    return true;
}

bool File::Seek(const std::uint64_t offset)
{
    LARGE_INTEGER place{};
    place.QuadPart = static_cast<LONGLONG>(offset);
    return SetFilePointerEx(handle_of(m_handle), place, nullptr, FILE_BEGIN) != FALSE;
}

bool File::Cut() { return SetEndOfFile(handle_of(m_handle)) != FALSE; }

bool File::Flush() { return FlushFileBuffers(handle_of(m_handle)) != FALSE; }

bool MoveOver(const std::filesystem::path& from, const std::filesystem::path& to)
{
    return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

bool Busy()
{
    const DWORD code = GetLastError();
    return code == ERROR_SHARING_VIOLATION || code == ERROR_ACCESS_DENIED;
}

bool SameVolume(const std::filesystem::path& left, const std::filesystem::path& right)
{
    wchar_t a[MAX_PATH]{};
    wchar_t b[MAX_PATH]{};
    return GetVolumePathNameW(left.c_str(), a, MAX_PATH) && GetVolumePathNameW(right.c_str(), b, MAX_PATH) && !_wcsicmp(a, b);
}

std::string LastError()
{
    const DWORD code = GetLastError();
    return code ? " (Windows error " + std::to_string(code) + ")" : std::string{};
}

std::string Key(const std::string_view path)
{
    std::string key = Net::Lowered(path);
    std::ranges::replace(key, '\\', '/');
    return key;
}

std::string Variable(const char* const name)
{
    std::string value(GetEnvironmentVariableA(name, nullptr, 0), '\0');
    if (!value.empty())
        value.resize(GetEnvironmentVariableA(name, value.data(), static_cast<DWORD>(value.size())));
    return value;
}
} // namespace ContentFiles
