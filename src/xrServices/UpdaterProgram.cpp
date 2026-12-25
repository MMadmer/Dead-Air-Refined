// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "UpdaterProgram.h"

#include "Platform/Update.h"
#include "xrContentSync/UpdateJournal.h"
#include "xrCore/Platform/File.h"
#include "xrCore/Platform/Program.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Text/CodePage.h"

namespace
{
// (The log is not open yet, and the game does not know its language.)
void tell_recovery_failed()
{
    if (xrDebug::Unattended())
        return;
    const std::u8string text = Platform::reads_russian() ?
        u8"Обновление игры было прервано, а средство обновления, которое должно вернуть прежние файлы, не запускается.\n\n"
        u8"Установите Dead Air: Refined в ту же папку поверх имеющихся файлов:\n" :
        u8"The update of the game was interrupted, and the updater that has to put the previous files back does not start.\n\n"
        u8"Install Dead Air: Refined into the same folder over the existing files:\n";
    const xr_string shown = Utf8ToPage(std::string(text.begin(), text.end()) + UpdateJournal::SetupPage);
    Platform::show_failure(nullptr, "Dead Air: Refined", shown.c_str(), false);
}
} // namespace

UpdaterProgram::Start UpdaterProgram::Launch(
    const std::filesystem::path& root, const std::filesystem::path& folder, std::vector<std::filesystem::path> arguments)
{
    // Held before the copy is written, so that two programs never prepare one updater, and by the updater from its first moment.
    const Platform::SharedName working(UpdateJournal::MutexName);
    if (!working.held())
        return Start::Taken;

    const std::filesystem::path updater = folder / Platform::kUpdaterCopy, restart = folder / "restart-command.bin";
    const std::filesystem::path::string_type line = Platform::command_line();
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    std::filesystem::copy_file(root / Platform::kUpdater, updater, std::filesystem::copy_options::overwrite_existing, error);
    // (With the zero at its end.)
    if (error || Platform::replace_file(restart, Platform::bytes_of(line.c_str(), (line.size() + 1) * sizeof(line.front())), true))
        return Start::Failed;

    arguments.insert(arguments.end(),
        {"--game-dir", root, "--wait-pid", std::to_string(Platform::process_id()), "--restart-command", restart});
    return Platform::start_program(updater, arguments, root, &working) ? Start::Done : Start::Failed;
}

bool UpdaterProgram::Recover()
{
    const std::filesystem::path root = Platform::program_folder();
    if (!UpdateJournal::Unfinished(root))
        return false;
    if (Launch(root, root / ".dead-air-x64" / "update-cache" / "recovery", {"--recover"}) == Start::Failed)
        tell_recovery_failed();
    return true;
}
