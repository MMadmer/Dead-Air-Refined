// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "ModuleUpdate.h"

#include "ContentHash.h"

#include <windows.h>

#include <unordered_map>
#include <unordered_set>

namespace
{
std::filesystem::path path_of(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }
} // namespace

ModuleUpdate::ModuleUpdate(Release release, std::filesystem::path installed, std::filesystem::path payload,
    std::filesystem::path cache)
    : m_release(std::move(release)), m_installed(std::move(installed)), m_payload(std::move(payload)), m_files(cache)
{
    for (const Asset& package : m_release.packages)
        m_packages.push_back(std::make_unique<RangeStore>(cache, "package-" + package.sha256.substr(0, 16), package.url, package.size));
}

std::filesystem::path ModuleUpdate::Installed(const File& file) const
{
    return m_installed.empty() ? m_installed : m_installed / path_of(file.path);
}

void ModuleUpdate::Want(const File& file)
{
    m_wanted.push_back(&file);
    m_files.Add({.name = file.path, .sha256 = file.sha256, .size = file.size, .local = Installed(file),
        .archive = m_packages[file.package].get(), .record = file.record});
}

std::uint64_t ModuleUpdate::Estimate(const std::atomic_bool& cancel)
{
    std::unordered_set<std::string> wanted;
    for (const File& file : m_release.files)
    {
        const std::filesystem::path local = Installed(file);
        std::error_code error;
        const std::uint64_t size = std::filesystem::file_size(local, error);
        // The manifest of another version is another file even when its size stayed.
        if ((!error && size == file.size && file.path != "mod.ltx") || !wanted.insert(file.sha256).second)
            continue;
        if (!error && !m_release.pack.name.empty() && size <= UpdatePack::MaximumFile)
            m_files.Hold(ContentHash::File(local.wstring(), cancel), local);
        Want(file);
    }
    if (!m_wanted.empty())
        m_files.ReadPack(m_release.pack, m_release.elsewhere, cancel);
    m_files.Choose(cancel);
    return m_files.DownloadBytes();
}

bool ModuleUpdate::HashInstalled(UpdateFiles::Progress progress, const std::atomic_bool& cancel)
{
    // Without a pack a file of a size the release does not name is good for nothing.
    std::unordered_set<std::uint64_t> sizes;
    for (const File& file : m_release.files)
        sizes.insert(file.size);
    const bool patches = !m_release.pack.name.empty();

    std::vector<std::pair<std::filesystem::path, std::uint64_t>> candidates;
    std::uint64_t total = 0;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(m_installed, std::filesystem::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error))
    {
        std::error_code entryError;
        if (!it->is_regular_file(entryError))
            continue;
        const std::uint64_t size = it->file_size(entryError);
        if (entryError || (!sizes.contains(size) && (!patches || size > UpdatePack::MaximumFile)))
            continue;
        candidates.emplace_back(it->path(), size);
        total += size;
    }

    progress.done.store(0, std::memory_order_release);
    progress.total.store(total, std::memory_order_release);
    for (const auto& [path, size] : candidates)
    {
        const std::string digest = ContentHash::File(path.wstring(), cancel);
        if (cancel.load(std::memory_order_acquire))
            return false;
        if (!digest.empty() && m_here.try_emplace(digest, path).second && size <= UpdatePack::MaximumFile)
            m_files.Hold(digest, path);
        progress.done.fetch_add(size, std::memory_order_acq_rel);
    }
    return true;
}

// The module laid down is the installed one plus what changed: copying the gigabytes that did not
// would be the slow part of an update.
bool ModuleUpdate::Link(const std::filesystem::path& source, const std::string& path)
{
    const std::filesystem::path target = m_payload / path_of(path);
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    if (m_links && CreateHardLinkW(target.c_str(), source.c_str(), nullptr))
        return true;
    if (m_links && GetLastError() == ERROR_ALREADY_EXISTS)
        return false;
    m_links = false;
    return CopyFileW(source.c_str(), target.c_str(), TRUE) != FALSE;
}

bool ModuleUpdate::Prepare(UpdateFiles::Progress progress, const std::atomic_bool& cancel, std::string& error)
{
    if (!HashInstalled(progress, cancel))
    {
        error = "cancelled";
        return false;
    }

    std::unordered_map<std::string, const File*> wanted;
    for (const File& file : m_release.files)
    {
        if (const auto here = m_here.find(file.sha256); here != m_here.end())
        {
            if (!Link(here->second, file.path))
            {
                error = "could not carry an installed file over";
                return false;
            }
            ++m_reused;
            continue;
        }
        m_writeBytes += file.size;
        if (const auto [first, fresh] = wanted.try_emplace(file.sha256, &file); !fresh)
        {
            m_repeats.emplace_back(&file, first->second);
            continue;
        }
        Want(file);
    }
    if (m_wanted.empty())
        return true;
    m_files.ReadPack(m_release.pack, m_release.elsewhere, cancel);
    m_files.Choose(cancel);
    if (cancel.load(std::memory_order_acquire))
    {
        error = "cancelled";
        return false;
    }
    return true;
}

bool ModuleUpdate::Write(std::size_t index, std::string& error)
{
    const File& file = *m_wanted[index];
    const UpdateFiles::File& way = m_files.Files()[index];
    const std::filesystem::path target = m_payload / path_of(file.path);
    std::error_code ignored;
    std::filesystem::create_directories(target.parent_path(), ignored);
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    const UpdateFiles::Sink sink = [&](const std::uint8_t* data, std::size_t size)
    { return static_cast<bool>(output.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size))); };

    error.clear();
    const bool made = way.how == UpdateFiles::File::How::Record ?
        UpdateFiles::ReadRecord(*way.archive, file.record, file.deflated, file.size, file.sha256, {}, sink) :
        m_files.Make(way, sink, error);
    output.close();
    if (made && !output.fail())
        return true;
    if (output.fail())
        error = "could not write a module file";
    else if (error.empty())
        error = "a file does not match the index: " + file.path;
    std::filesystem::remove(target, ignored);
    return false;
}

bool ModuleUpdate::Build(UpdateFiles::Progress progress, const std::atomic_bool& cancel, std::string& error)
{
    if (!m_files.Fetch(m_files.Files(), progress, cancel, error))
        return false;
    for (std::size_t index = 0; index != m_wanted.size(); ++index)
    {
        for (unsigned attempt = 0; !Write(index, error); ++attempt)
        {
            if (cancel.load(std::memory_order_acquire))
            {
                error = "cancelled";
                return false;
            }
            UpdateFiles::File& file = m_files.Files()[index];
            if ((attempt && file.how == UpdateFiles::File::How::Record) || !m_files.FetchAgain(file, attempt != 0, progress, cancel, error))
                return false;
        }
        if (cancel.load(std::memory_order_acquire))
        {
            error = "cancelled";
            return false;
        }
    }
    for (const auto& [file, same] : m_repeats)
        if (!Link(m_payload / path_of(same->path), file->path))
        {
            error = "could not write a module file";
            return false;
        }
    return true;
}
