// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "File.h"

#include <sys/stat.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace Platform
{
namespace
{
constexpr DWORD SHARE_ALL = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

class FileHandle
{
public:
    explicit FileHandle(const HANDLE handle) : m_handle(handle) {}
    ~FileHandle()
    {
        if (*this)
            CloseHandle(m_handle);
    }
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;

    explicit operator bool() const { return m_handle && m_handle != INVALID_HANDLE_VALUE; }
    operator HANDLE() const { return m_handle; }

private:
    HANDLE m_handle;
};

std::error_code last_error() { return {static_cast<int>(GetLastError()), std::system_category()}; }

std::wstring full_name(pcstr path)
{
    std::wstring wide(strlen(path), L'\0');
    wide.resize(MultiByteToWideChar(CP_ACP, 0, path, static_cast<int>(strlen(path)), wide.data(), static_cast<int>(wide.size())));
    std::wstring full(GetFullPathNameW(wide.c_str(), 0, nullptr, nullptr), L'\0');
    full.resize(GetFullPathNameW(wide.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr));
    return full;
}

bool holds(const std::wstring& name, const u8* data, size_t size)
{
    const FileHandle file(CreateFileW(name.c_str(), GENERIC_READ, SHARE_ALL, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    LARGE_INTEGER there;
    if (!file || !GetFileSizeEx(file, &there) || static_cast<u64>(there.QuadPart) != size)
        return false;
    std::vector<u8> block(std::min<size_t>(size, 64 * 1024));
    while (size)
    {
        DWORD read = 0;
        if (!ReadFile(file, block.data(), static_cast<DWORD>(std::min(size, block.size())), &read, nullptr) || !read ||
            memcmp(block.data(), data, read) != 0)
            return false;
        data += read;
        size -= read;
    }
    return true;
}

// Scanners and indexers hold a file they have just seen for some milliseconds. Tries again for a quarter of a second.
template <typename Try>
bool insist(Try&& attempt)
{
    for (DWORD pause = 1;; pause *= 2)
    {
        if (attempt())
            return true;
        const DWORD error = GetLastError();
        if (pause > 128 || (error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION && error != ERROR_ACCESS_DENIED))
            return false;
        Sleep(pause);
    }
}

bool write_all(const HANDLE file, const u8* data, size_t size)
{
    while (size)
    {
        DWORD written = 0;
        if (!WriteFile(file, data, static_cast<DWORD>(std::min<size_t>(size, 1u << 30)), &written, nullptr))
            return false;
        data += written;
        size -= written;
    }
    return true;
}

bool take_name(const HANDLE file, const std::wstring& name)
{
    std::vector<std::max_align_t> storage((sizeof(FILE_RENAME_INFO) + name.size() * sizeof(wchar_t)) / sizeof(std::max_align_t) + 1);
    auto* const info = reinterpret_cast<FILE_RENAME_INFO*>(storage.data());
    info->ReplaceIfExists = TRUE;
    info->FileNameLength = static_cast<DWORD>(name.size() * sizeof(wchar_t));
    memcpy(info->FileName, name.c_str(), (name.size() + 1) * sizeof(wchar_t));
    return SetFileInformationByHandle(file, FileRenameInfo, info, static_cast<DWORD>(storage.size() * sizeof(std::max_align_t)));
}
} // namespace

std::optional<FileInfo> file_info(pcstr path)
{
    struct _stat64 info;
    if (_stat64(path, &info) != 0)
        return std::nullopt;
    return FileInfo{static_cast<u64>(info.st_size), info.st_mtime, (info.st_mode & _S_IFDIR) != 0};
}

FileMapping::FileMapping(pcstr path)
{
    const FileHandle file(CreateFileA(path, GENERIC_READ, SHARE_ALL, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    LARGE_INTEGER size;
    if (!file || !GetFileSizeEx(file, &size))
        return;
    if (size.QuadPart)
    {
        const FileHandle section(CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr));
        if (section)
            m_data = static_cast<const u8*>(MapViewOfFile(section, FILE_MAP_READ, 0, 0, 0));
        if (!m_data)
            return;
    }
    m_size = static_cast<size_t>(size.QuadPart);
    m_open = true;
}

FileMapping::~FileMapping()
{
    if (m_data)
        UnmapViewOfFile(m_data);
}

std::error_code replace_file(pcstr path, const void* data, const size_t size, const bool durable)
{
    const auto* const bytes = static_cast<const u8*>(data);
    const std::wstring name = full_name(path);
    if (holds(name, bytes, size))
        return {};

    // The draft is held from its first byte to its last name, so two writers of one file follow each other.
    const std::wstring draft = name + L".tmp";
    HANDLE opened = INVALID_HANDLE_VALUE;
    const auto open = [&] {
        opened = CreateFileW(draft.c_str(), GENERIC_WRITE | DELETE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        return opened != INVALID_HANDLE_VALUE;
    };
    if (!insist(open))
    {
        if (GetLastError() != ERROR_PATH_NOT_FOUND)
            return last_error();
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::path(name).parent_path(), error);
        if (error)
            return error;
        if (!insist(open))
            return last_error();
    }
    const FileHandle file(opened);

    if (write_all(file, bytes, size) && (!durable || FlushFileBuffers(file)))
    {
        const DWORD attributes = GetFileAttributesW(name.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY))
            SetFileAttributesW(name.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
        if (insist([&] { return take_name(file, name); }))
            return {};
    }
    const std::error_code error = last_error();
    FILE_DISPOSITION_INFO gone{TRUE};
    SetFileInformationByHandle(file, FileDispositionInfo, &gone, sizeof(gone));
    return error;
}
} // namespace Platform
