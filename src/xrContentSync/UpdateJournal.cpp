// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "UpdateJournal.h"

#include "Platform/Files.h"

#include <algorithm>
#include <fstream>
#include <string>

namespace
{
std::filesystem::path journal_path(const std::filesystem::path& root)
{
    return root / L".dead-air-x64" / L"update-journal.txt";
}
} // namespace

namespace UpdateJournal
{
std::filesystem::path Backups(const std::filesystem::path& root) { return root / L".dead-air-x64" / L"backups"; }

bool Begin(const std::filesystem::path& root, const std::filesystem::path& backup)
{
    const std::u8string name = backup.filename().u8string();
    ContentFiles::File journal(journal_path(root), ContentFiles::File::Open::Create);
    return journal && journal.Write(name.data(), name.size()) && journal.Flush();
}

void End(const std::filesystem::path& root)
{
    std::error_code error;
    std::filesystem::remove(journal_path(root), error);
}

bool Unfinished(const std::filesystem::path& root)
{
    std::error_code error;
    return std::filesystem::is_regular_file(journal_path(root), error);
}

std::filesystem::path Backup(const std::filesystem::path& root)
{
    std::ifstream input(journal_path(root), std::ios::binary);
    std::string name;
    std::getline(input, name);
    // One folder of the backups and nothing else, named the way the updater names it.
    const auto plain = [](char c)
    { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' || c == '_'; };
    if (name.empty() || name == "." || name == ".." || !std::ranges::all_of(name, plain))
        return {};
    std::filesystem::path backup = Backups(root) / name;
    std::error_code error;
    return std::filesystem::is_directory(backup / L"files", error) ? backup : std::filesystem::path{};
}
} // namespace UpdateJournal
