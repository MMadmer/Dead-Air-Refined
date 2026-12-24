// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "DiskFiles.h"

#include "Text/CodePage.h"

#include <chrono>
#include <mutex>
#include <unordered_map>

namespace
{
std::string lowered(std::string_view name)
{
    std::string low(name);
    for (char& c : low)
        c = LowerOf(c, CodePage::Cyrillic);
    return low;
}

// What the folders of the disk hold, by the lower case of the names.
class Folders
{
    struct Folder
    {
        s64 modified{};
        s64 read{};
        std::unordered_map<std::string, std::string> names;
    };
    std::mutex m_lock;
    std::unordered_map<std::string, Folder> m_folders;

public:
    // The name in the folder that `name` means; empty when there is none.
    std::string name_in(const std::string& path, const std::string_view name)
    {
        const auto info = Platform::file_info(path.c_str());
        if (!info || !info->folder)
            return {};
        std::lock_guard lock(m_lock);
        Folder& folder = m_folders[path];
        // (A file may appear within the second the folder was read in, and leave its time as it was.)
        if (folder.modified != info->modified || folder.read - folder.modified < 2)
        {
            folder.modified = info->modified;
            folder.read = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            folder.names.clear();
            for (Platform::FolderEntry& entry : Platform::folder_entries(path.c_str()))
                folder.names.try_emplace(lowered(entry.name), std::move(entry.name));
        }
        const auto it = folder.names.find(lowered(name));
        return it == folder.names.end() ? std::string() : it->second;
    }
};

template <typename Bytes>
DiskRead read_whole(pcstr path, Bytes& out, const u64 limit)
{
    out.clear();
    std::FILE* const file = Platform::open_file(DiskName(path), "rb");
    if (!file)
        return DiskRead::Missing;
    const auto size = Platform::file_size(file);
    if (size && *size <= limit)
    {
        out.resize(static_cast<size_t>(*size));
        out.resize(std::fread(out.data(), 1, out.size(), file));
    }
    std::fclose(file);
    return !size ? DiskRead::Missing : *size > limit ? DiskRead::TooLarge : DiskRead::Done;
}
} // namespace

void DiskName::find()
{
    if (!*m_path || Platform::file_info(m_path))
        return;
    static Folders folders;
    const std::string_view path = m_path;
    size_t at = path.find_first_not_of("\\/");
    if (at == std::string_view::npos)
        return;
    m_found = at ? path.substr(0, at) : "";
    while (at < path.size())
    {
        const size_t end = std::min(path.find_first_of("\\/", at), path.size());
        const std::string_view part = path.substr(at, end - at);
        const size_t next = std::min(path.find_first_not_of("\\/", end), path.size());
        const std::string there = part == "." || part == ".." || Platform::file_info((m_found + std::string(part)).c_str()) ?
            std::string(part) :
            folders.name_in(m_found.empty() ? "." : m_found, part);
        if (there.empty())
        {
            m_found += path.substr(at);
            break;
        }
        m_found += there;
        if (next > end)
            m_found += _DELIMITER;
        at = next;
    }
    m_path = m_found.c_str();
}

DiskRead ReadDiskFile(pcstr path, xr_string& out, const u64 limit) { return read_whole(path, out, limit); }
DiskRead ReadDiskFile(pcstr path, xr_vector<u8>& out, const u64 limit) { return read_whole(path, out, limit); }
