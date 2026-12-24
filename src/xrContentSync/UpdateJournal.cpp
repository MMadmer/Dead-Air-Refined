// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "UpdateJournal.h"

#include <windows.h>

#include <fstream>

namespace
{
std::filesystem::path journal_path(const std::filesystem::path& root)
{
    return root / L".dead-air-x64" / L"update-journal.txt";
}

bool write_through(const std::filesystem::path& path, const void* data, std::size_t size)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr) && written == size && FlushFileBuffers(file);
    CloseHandle(file);
    return ok;
}
} // namespace

namespace UpdateJournal
{
std::filesystem::path Backups(const std::filesystem::path& root) { return root / L".dead-air-x64" / L"backups"; }

bool Begin(const std::filesystem::path& root, const std::filesystem::path& backup)
{
    const std::u8string name = backup.filename().u8string();
    return write_through(journal_path(root), name.data(), name.size());
}

void End(const std::filesystem::path& root) { DeleteFileW(journal_path(root).c_str()); }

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
    // One folder of the backups and nothing else.
    if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\:") != std::string::npos)
        return {};
    std::filesystem::path backup = Backups(root) / std::filesystem::path(std::u8string(name.begin(), name.end()));
    std::error_code error;
    return std::filesystem::is_directory(backup / L"files", error) ? backup : std::filesystem::path{};
}

bool StartRecovery(const std::filesystem::path& root, const std::wstring& commandLine)
{
    if (const HANDLE working = OpenMutexW(SYNCHRONIZE, FALSE, MutexName))
    {
        CloseHandle(working);
        return true;
    }

    // It runs beside the installation: the snapshot holds the updater as well.
    const std::filesystem::path cache = root / L".dead-air-x64" / L"update-cache" / L"recovery";
    const std::filesystem::path updater = cache / L"ApplyUpdate.exe";
    const std::filesystem::path restart = cache / L"restart-command.bin";
    std::error_code error;
    std::filesystem::create_directories(cache, error);
    if (!CopyFileW((root / L"DeadAirUpdater.exe").c_str(), updater.c_str(), FALSE) ||
        !write_through(restart, commandLine.c_str(), (commandLine.size() + 1) * sizeof(wchar_t)))
        return false;

    std::wstring command = L"\"" + updater.wstring() + L"\" --recover --game-dir \"" + root.wstring() + L"\" --wait-pid " +
        std::to_wstring(GetCurrentProcessId()) + L" --restart-command \"" + restart.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(updater.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, root.c_str(),
            &startup, &process))
        return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}
} // namespace UpdateJournal
