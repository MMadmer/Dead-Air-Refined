// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "File.h"
#include "xrCore/Threading/ThreadUtil.h"

#include <sys/stat.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <mutex>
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

std::wstring full_name(const std::wstring& path)
{
    std::wstring full(GetFullPathNameW(path.c_str(), 0, nullptr, nullptr), L'\0');
    full.resize(GetFullPathNameW(path.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr));
    return full;
}

bool holds(const std::wstring& name, std::span<const Bytes> parts)
{
    const FileHandle file(CreateFileW(name.c_str(), GENERIC_READ, SHARE_ALL, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    size_t size = 0;
    for (const Bytes part : parts)
        size += part.size();
    LARGE_INTEGER there;
    if (!file || !GetFileSizeEx(file, &there) || static_cast<u64>(there.QuadPart) != size)
        return false;
    std::vector<u8> block(std::min<size_t>(size, 64 * 1024));
    for (Bytes left : parts)
    {
        while (!left.empty())
        {
            DWORD read = 0;
            if (!ReadFile(file, block.data(), static_cast<DWORD>(std::min(left.size(), block.size())), &read, nullptr) || !read ||
                memcmp(block.data(), left.data(), read) != 0)
                return false;
            left = left.subspan(read);
        }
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

bool write_all(const HANDLE file, std::span<const Bytes> parts, const bool durable)
{
    for (Bytes left : parts)
    {
        while (!left.empty())
        {
            DWORD written = 0;
            if (!WriteFile(file, left.data(), static_cast<DWORD>(std::min<size_t>(left.size(), 1u << 30)), &written, nullptr))
                return false;
            left = left.subspan(written);
        }
    }
    return !durable || FlushFileBuffers(file);
}

bool take_name(const HANDLE file, const std::wstring& name)
{
    std::vector<std::max_align_t> storage((sizeof(FILE_RENAME_INFO) + name.size() * sizeof(wchar_t)) / sizeof(std::max_align_t) + 1);
    auto* const info = reinterpret_cast<FILE_RENAME_INFO*>(storage.data());
    info->FileNameLength = static_cast<DWORD>(name.size() * sizeof(wchar_t));
    memcpy(info->FileName, name.c_str(), (name.size() + 1) * sizeof(wchar_t));
    const auto rename = [&](const FILE_INFO_BY_HANDLE_CLASS how) {
        return SetFileInformationByHandle(file, how, info, static_cast<DWORD>(storage.size() * sizeof(std::max_align_t))) != FALSE;
    };
    // The first way takes the name from a file that somebody still reads; a disk of another system (FAT) knows the second.
    // (FileRenameInfoEx: the headers name it for programs of Windows 10 alone.)
    constexpr auto kReplaceOpen = static_cast<FILE_INFO_BY_HANDLE_CLASS>(22);
    info->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
    if (rename(kReplaceOpen))
        return true;
    if (const DWORD error = GetLastError(); error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED)
        return false;
    info->Flags = 0;
    info->ReplaceIfExists = TRUE;
    return rename(FileRenameInfo);
}

bool write_over(const std::wstring& name, std::span<const Bytes> parts, const bool durable)
{
    const FileHandle file(CreateFileW(name.c_str(), GENERIC_WRITE, SHARE_ALL, nullptr, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    return file && write_all(file, parts, durable);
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

std::error_code replace_file(pcstr path, const std::span<const Bytes> parts, const bool durable)
{
    const int length = static_cast<int>(strlen(path));
    std::wstring wide(length, L'\0');
    wide.resize(MultiByteToWideChar(CP_ACP, 0, path, length, wide.data(), length));
    return replace_file(std::filesystem::path(std::move(wide)), parts, durable);
}

std::error_code replace_file(const std::filesystem::path& path, const std::span<const Bytes> parts, const bool durable)
{
    const std::wstring name = full_name(path.native());
    if (holds(name, parts))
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

    std::error_code error;
    if (!write_all(file, parts, durable))
        error = last_error();
    else
    {
        const DWORD attributes = GetFileAttributesW(name.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY))
            SetFileAttributesW(name.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
        if (insist([&] { return take_name(file, name); }))
            return {};
        error = last_error();
        if (write_over(name, parts, durable))
            error.clear();
    }
    FILE_DISPOSITION_INFO gone{TRUE};
    SetFileInformationByHandle(file, FileDispositionInfo, &gone, sizeof(gone));
    return error;
}

void flush_behind(pcstr path)
{
    struct State
    {
        std::mutex lock;
        std::vector<std::string> waiting;
        bool running{};
    };
    // Never destroyed: the thread may outlive the statics of a program that ends.
    static State& s_state = *new State;

    std::lock_guard asking(s_state.lock);
    if (std::ranges::find(s_state.waiting, path) == s_state.waiting.end())
        s_state.waiting.emplace_back(path);
    if (std::exchange(s_state.running, true))
        return;
    Threading::SpawnThread("File flush", [] {
        for (;;)
        {
            std::string name;
            {
                std::lock_guard taking(s_state.lock);
                if (s_state.waiting.empty())
                {
                    s_state.running = false;
                    return;
                }
                name = std::move(s_state.waiting.back());
                s_state.waiting.pop_back();
            }
            const FileHandle file(CreateFileA(name.c_str(), GENERIC_WRITE, SHARE_ALL, nullptr, OPEN_EXISTING, 0, nullptr));
            if (file)
                FlushFileBuffers(file);
        }
    });
}
} // namespace Platform
