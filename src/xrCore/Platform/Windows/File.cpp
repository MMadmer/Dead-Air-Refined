// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/File.h"
#include "xrCore/Platform/WideText.h"

#include <windows.h>
#include <io.h>
#include <share.h>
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

constexpr s64 kTicksPerSecond = 10'000'000, kSecondsTo1970 = 11'644'473'600;

s64 seconds_of(const FILETIME& time)
{
    return static_cast<s64>(static_cast<u64>(time.dwHighDateTime) << 32 | time.dwLowDateTime) / kTicksPerSecond - kSecondsTo1970;
}

u64 size_of(const auto& entry) { return static_cast<u64>(entry.nFileSizeHigh) << 32 | entry.nFileSizeLow; }

// Empty when the page lacks one of the characters.
std::string narrow(const std::wstring_view text)
{
    // (The page may be UTF-8, which lacks none and takes neither the flag nor the answer.)
    const bool all = GetACP() == CP_UTF8;
    BOOL lacks = FALSE;
    std::string said(text.size() * 4, '\0');
    said.resize(WideCharToMultiByte(CP_ACP, all ? 0 : WC_NO_BEST_FIT_CHARS, text.data(), static_cast<int>(text.size()), said.data(),
        static_cast<int>(said.size()), nullptr, all ? nullptr : &lacks));
    return lacks ? std::string() : said;
}

template <typename Visitor>
void visit(std::wstring mask, Visitor&& visitor)
{
    if (!mask.empty() && mask.back() != L'\\' && mask.back() != L'/')
        mask += L'\\';
    mask += L'*';
    WIN32_FIND_DATAW entry;
    const HANDLE search = FindFirstFileExW(mask.c_str(), FindExInfoBasic, &entry, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (search == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (wcscmp(entry.cFileName, L".") != 0 && wcscmp(entry.cFileName, L"..") != 0)
            visitor(entry);
    } while (FindNextFileW(search, &entry));
    FindClose(search);
}

void remove_tree(const std::wstring& path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return;
    if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT))
    {
        visit(path, [&](const WIN32_FIND_DATAW& entry) {
            const std::wstring child = path + L'\\' + entry.cFileName;
            if (entry.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                SetFileAttributesW(child.c_str(), entry.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
            if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                remove_tree(child);
            else
                DeleteFileW(child.c_str());
        });
    }
    RemoveDirectoryW(path.c_str());
}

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

bool nothing_there(const DWORD error) { return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND; }

// Scanners and indexers hold a file they have just seen for some milliseconds. Tries again for a quarter of a second, and
// leaves the last error behind. Access is also denied where a wait changes nothing - in a folder nobody may write, by a file
// marked read only, by a folder of that name: only another file of that name, held or about to go, is waited for then. When
// it has gone between the refusal and the question, one more try is due.
template <typename Try>
bool insist(const std::wstring& name, Try&& attempt)
{
    bool freed = false;
    for (DWORD pause = 1;; pause *= 2)
    {
        if (attempt())
            return true;
        const DWORD error = GetLastError();
        bool held = error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION;
        if (error == ERROR_ACCESS_DENIED)
        {
            const DWORD attributes = GetFileAttributesW(name.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES)
                held = !(attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY));
            else
                held = !nothing_there(GetLastError()) || !std::exchange(freed, true);
        }
        if (!held || pause > 128)
        {
            SetLastError(error);
            return false;
        }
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
    info->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
    if (rename(FileRenameInfoEx))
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
    const auto told = [](const auto& info) {
        return FileInfo{size_of(info), seconds_of(info.ftLastWriteTime), (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0};
    };
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &info))
        return std::nullopt;
    if (!(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return told(info);
    // Of a link: what it leads to.
    const FileHandle file(CreateFileA(path, 0, SHARE_ALL, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    BY_HANDLE_FILE_INFORMATION target;
    return file && GetFileInformationByHandle(file, &target) ? std::optional(told(target)) : std::nullopt;
}

bool name_exists(pcstr path) { return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES || !nothing_there(GetLastError()); }

std::filesystem::path native_path(pcstr path) { return WidenAnsi(path); }
std::string engine_name(const std::filesystem::path& path) { return NarrowAnsi(path.native()); }

std::vector<FolderEntry> folder_entries(pcstr folder)
{
    std::vector<FolderEntry> entries;
    const std::string_view path = folder;
    const std::string base = path.empty() || path.ends_with('\\') || path.ends_with('/') ? folder : std::string(path) + '\\';
    visit(WidenAnsi(path), [&](const WIN32_FIND_DATAW& entry) {
        std::string name = narrow(entry.cFileName);
        if (name.empty())
            return;
        const auto marked = [&](const DWORD mark) { return (entry.dwFileAttributes & mark) != 0; };
        FolderEntry told{std::move(name), size_of(entry), seconds_of(entry.ftLastWriteTime), marked(FILE_ATTRIBUTE_DIRECTORY),
            marked(FILE_ATTRIBUTE_HIDDEN), marked(FILE_ATTRIBUTE_SYSTEM)};
        if (!told.folder && marked(FILE_ATTRIBUTE_REPARSE_POINT))
        {
            if (const auto target = file_info((base + told.name).c_str()))
            {
                told.size = target->size;
                told.modified = target->modified;
            }
        }
        entries.push_back(std::move(told));
    });
    std::ranges::sort(entries, name_before, &FolderEntry::name);
    return entries;
}

bool set_apart(const std::filesystem::path& path)
{
    const DWORD marks = GetFileAttributesW(path.c_str());
    return marks != INVALID_FILE_ATTRIBUTES && (marks & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT));
}

bool make_folder(pcstr path)
{
    if (CreateDirectoryA(path, nullptr))
        return true;
    const auto there = file_info(path);
    return there && there->folder;
}

bool remove_file(pcstr path) { return insist(WidenAnsi(path), [&] { return DeleteFileA(path) != FALSE; }); }

bool remove_empty_folder(pcstr path) { return RemoveDirectoryA(path) != FALSE; }

void remove_folder(pcstr path) { remove_tree(WidenAnsi(path)); }

std::error_code rename(pcstr from, pcstr to, const bool replace)
{
    const auto move = [&] { return MoveFileExA(from, to, replace ? MOVEFILE_REPLACE_EXISTING : 0) != FALSE; };
    return insist(WidenAnsi(to), move) ? std::error_code{} : last_error();
}

std::error_code set_modified(pcstr path, const s64 seconds)
{
    const FileHandle file(CreateFileA(path, FILE_WRITE_ATTRIBUTES, SHARE_ALL, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    ULARGE_INTEGER ticks;
    ticks.QuadPart = static_cast<u64>((seconds + kSecondsTo1970) * kTicksPerSecond);
    const FILETIME time{ticks.LowPart, ticks.HighPart};
    return file && SetFileTime(file, nullptr, &time, &time) ? std::error_code{} : last_error();
}

std::string full_path(pcstr path)
{
    // (The CRT's takes a path below a root of any depth; GetFullPathNameA ends at MAX_PATH.)
    char full[1024];
    return _fullpath(full, path, std::size(full)) ? full : "";
}

size_t root_length(const std::string_view full) { return full.size() >= 3 && full[1] == ':' && full[2] == '\\' ? 3 : 0; }

std::string real_path(pcstr path)
{
    const FileHandle file(CreateFileA(path, 0, SHARE_ALL, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    char name[1024];
    const DWORD length = file ? GetFinalPathNameByHandleA(file, name, static_cast<DWORD>(std::size(name)), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS) : 0;
    if (!length || length >= std::size(name))
        return {};
    std::string_view real(name, length);
    if (real.starts_with("\\\\?\\UNC\\"))
        return "\\\\" + std::string(real.substr(8));
    if (real.starts_with("\\\\?\\"))
        real.remove_prefix(4);
    return std::string(real);
}

std::FILE* open_file(pcstr path, pcstr mode)
{
    char closed[8];
    strcpy_s(closed, mode);
    strcat_s(closed, "N");
    return _fsopen(path, closed, _SH_DENYNO);
}

std::optional<u64> file_size(std::FILE* file)
{
    const s64 size = _filelengthi64(_fileno(file));
    return size < 0 ? std::nullopt : std::optional(static_cast<u64>(size));
}

bool seek_file(std::FILE* file, const u64 position) { return _fseeki64(file, static_cast<s64>(position), SEEK_SET) == 0; }
u64 tell_file(std::FILE* file) { return static_cast<u64>(std::max<s64>(_ftelli64(file), 0)); }
bool flush_file(std::FILE* file) { return !std::fflush(file) && !_commit(_fileno(file)); }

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
    if (!insist(draft, open))
    {
        if (GetLastError() != ERROR_PATH_NOT_FOUND)
            return last_error();
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::path(name).parent_path(), error);
        if (error)
            return error;
        if (!insist(draft, open))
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
        if (insist(name, [&] { return take_name(file, name); }))
            return {};
        error = last_error();
        if (write_over(name, parts, durable))
            error.clear();
    }
    FILE_DISPOSITION_INFO gone{TRUE};
    SetFileInformationByHandle(file, FileDispositionInfo, &gone, sizeof(gone));
    return error;
}

void fetch_mapped_pages(const std::span<const Bytes> parts)
{
    std::vector<WIN32_MEMORY_RANGE_ENTRY> ranges;
    ranges.reserve(parts.size());
    for (const Bytes part : parts)
        ranges.push_back({const_cast<u8*>(part.data()), part.size()});
    PrefetchVirtualMemory(GetCurrentProcess(), ranges.size(), ranges.data(), 0);
}

void forget_mapped_pages(const u8* data, const size_t size)
{
    // Unlocking what is not locked only takes the pages out of the working set. In steps: the pages' lock is the process's.
    constexpr size_t step = size_t{4} << 20;
    for (size_t at = 0; at < size; at += step)
        VirtualUnlock(const_cast<u8*>(data) + at, std::min(step, size - at));
}

void forget_cached_file(pcstr path)
{
    // The system empties the cache of a file that is opened to be read past it.
    const FileHandle file(CreateFileA(path, GENERIC_READ, SHARE_ALL, nullptr, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, nullptr));
}

bool flush_to_disk(pcstr path)
{
    HANDLE opened = INVALID_HANDLE_VALUE;
    const auto open = [&] {
        opened = CreateFileA(path, GENERIC_WRITE, SHARE_ALL, nullptr, OPEN_EXISTING, 0, nullptr);
        return opened != INVALID_HANDLE_VALUE;
    };
    if (!insist(WidenAnsi(path), open))
        return false;
    const FileHandle file(opened);
    return FlushFileBuffers(file) != FALSE;
}
} // namespace Platform
