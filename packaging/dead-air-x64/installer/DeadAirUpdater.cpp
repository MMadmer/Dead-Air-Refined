#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

// The content system's shared core, linked into this executable. It depends on
// nothing but the standard library and the OS, which is the entire reason it can be: the game
// and this program must never disagree about a manifest, a hash or a latch, and the only way
// to guarantee that is to give them the same translation units.
#include "xrContentSync/ContentCommit.h"
#include "xrContentSync/ContentDownload.h"
#include "xrContentSync/ContentManifest.h"
#include "xrContentSync/ContentPaths.h"
#include "xrContentSync/ContentResolver.h"
#include "xrContentSync/ContentState.h"
#include "xrContentSync/UpdateApply.h"
#include "xrContentSync/UpdateJournal.h"

namespace
{
// What this invocation is for. The mode is decided before any option is demanded, because the
// content modes are launched standalone - without --wait-pid or --restart-command - and a
// parser that insisted on those would answer a content command line with a modal error box
// that nobody can see under a silent install.
enum class Mode
{
    Apply,
    Finish,
    Recover,
    ContentPlan,
    ContentFetch,
    ContentCommit
};

struct Arguments
{
    Mode mode{Mode::Apply};
    std::filesystem::path gameDirectory;
    std::filesystem::path archive;
    std::filesystem::path restartCommand;
    std::filesystem::path cache;
    // Touched by the caller to cancel a running fetch. Polled, rather than signalled, so the
    // Inno wizard can create it with nothing but a file write.
    std::filesystem::path cancelFlag;
    std::wstring version;
    std::wstring digest;
    DWORD waitPid{};
    // Appended to an ordinary apply command line. An updater from before the content system
    // simply never reads the token, which is what lets 1.3.5 apply the 1.4.0 payload without
    // knowing content exists - the launched 1.4.0 then repairs what is missing.
    bool commitContent{};
};

// Scans the whole span rather than returning on the first hit, and refuses a value that is
// itself an option. With five modes assembling command lines, `--archive --version 1.4.0`
// silently yielding an archive path of "--version", or a duplicated --game-dir quietly
// resolving in favour of the first, stops being theoretical.
std::optional<std::wstring> value_after(std::span<wchar_t*> arguments, std::wstring_view name)
{
    std::optional<std::wstring> found;
    for (size_t index = 1; index < arguments.size(); ++index)
    {
        if (name != arguments[index])
            continue;
        if (index + 1 >= arguments.size() || std::wstring_view(arguments[index + 1]).starts_with(L"--"))
            return std::nullopt;
        if (found)
            return std::nullopt;
        found = arguments[index + 1];
    }
    return found;
}

bool has_flag(std::span<wchar_t*> arguments, std::wstring_view name)
{
    for (size_t index = 1; index < arguments.size(); ++index)
    {
        if (name == arguments[index])
            return true;
    }
    return false;
}

bool parse_unsigned(std::wstring_view value, DWORD& result)
{
    const std::wstring terminated(value);
    wchar_t* parsedEnd = nullptr;
    const unsigned long long converted = wcstoull(terminated.c_str(), &parsedEnd, 10);
    if (!parsedEnd || parsedEnd == terminated.c_str() || *parsedEnd ||
        converted > (std::numeric_limits<DWORD>::max)())
        return false;
    result = static_cast<DWORD>(converted);
    return true;
}

bool valid_version(std::wstring_view value)
{
    size_t component = 0;
    size_t digits = 0;
    for (const wchar_t character : value)
    {
        if (character >= L'0' && character <= L'9')
        {
            ++digits;
            continue;
        }
        if (character != L'.' || !digits || component == 2)
            return false;
        ++component;
        digits = 0;
    }
    return component == 2 && digits;
}

bool valid_digest(std::wstring_view value)
{
    constexpr std::wstring_view prefix = L"sha256:";
    if (!value.starts_with(prefix) || value.size() != prefix.size() + 64)
        return false;
    return std::ranges::all_of(value.substr(prefix.size()), [](wchar_t character)
    {
        return (character >= L'0' && character <= L'9') ||
            (character >= L'a' && character <= L'f') || (character >= L'A' && character <= L'F');
    });
}

std::optional<Arguments> parse_arguments()
{
    int count = 0;
    wchar_t** raw = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!raw)
        return std::nullopt;
    const std::span arguments(raw, static_cast<size_t>(count));

    Arguments result;

    // Mode first, options second. --finish is checked before the content modes so an
    // old-shaped command line behaves bit for bit as it always has.
    if (has_flag(arguments, L"--finish"))
        result.mode = Mode::Finish;
    else if (has_flag(arguments, L"--recover"))
        result.mode = Mode::Recover;
    else if (has_flag(arguments, L"--content-plan"))
        result.mode = Mode::ContentPlan;
    else if (has_flag(arguments, L"--content-fetch"))
        result.mode = Mode::ContentFetch;
    else if (has_flag(arguments, L"--content-commit") && !value_after(arguments, L"--archive"))
        result.mode = Mode::ContentCommit;

    if (result.mode == Mode::ContentPlan || result.mode == Mode::ContentFetch ||
        result.mode == Mode::ContentCommit)
    {
        // Content modes take a game directory and nothing else. In particular they never take
        // a manifest path: the trust root is the installed manifest at its pinned location,
        // and accepting one on a command line would let anything nominate what "complete"
        // means.
        const auto gameDirectory = value_after(arguments, L"--game-dir");
        if (!gameDirectory || gameDirectory->empty())
        {
            LocalFree(raw);
            return std::nullopt;
        }
        result.gameDirectory = *gameDirectory;
        if (const auto cancel = value_after(arguments, L"--cancel-flag"))
            result.cancelFlag = *cancel;
        LocalFree(raw);
        return result;
    }

    const auto waitPid = value_after(arguments, L"--wait-pid");
    const auto restart = value_after(arguments, L"--restart-command");
    if (!waitPid || !restart || !parse_unsigned(*waitPid, result.waitPid))
    {
        LocalFree(raw);
        return std::nullopt;
    }
    result.restartCommand = *restart;

    if (result.mode == Mode::Finish)
    {
        const auto cache = value_after(arguments, L"--cache");
        if (!cache)
        {
            LocalFree(raw);
            return std::nullopt;
        }
        result.cache = *cache;
    }
    else if (result.mode == Mode::Recover)
    {
        const auto gameDirectory = value_after(arguments, L"--game-dir");
        if (!gameDirectory)
        {
            LocalFree(raw);
            return std::nullopt;
        }
        result.gameDirectory = *gameDirectory;
        result.cache = result.restartCommand.parent_path();
    }
    else
    {
        result.commitContent = has_flag(arguments, L"--content-commit");
        const auto gameDirectory = value_after(arguments, L"--game-dir");
        const auto archive = value_after(arguments, L"--archive");
        const auto version = value_after(arguments, L"--version");
        const auto digest = value_after(arguments, L"--digest");
        if (!gameDirectory || !archive || !version || !digest || !valid_version(*version) || !valid_digest(*digest))
        {
            LocalFree(raw);
            return std::nullopt;
        }
        result.gameDirectory = *gameDirectory;
        result.archive = *archive;
        result.version = *version;
        result.digest = *digest;
    }

    LocalFree(raw);
    return result;
}

bool wait_for_process(DWORD processId)
{
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, processId);
    if (!process)
        return GetLastError() == ERROR_INVALID_PARAMETER;
    const DWORD wait = WaitForSingleObject(process, 5 * 60 * 1000);
    CloseHandle(process);
    return wait == WAIT_OBJECT_0;
}

std::wstring utf8_to_wide(std::string_view value)
{
    if (value.empty())
        return {};
    const int length = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0)
        return {};
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), length);
    return result;
}

std::string wide_to_utf8(std::wstring_view value)
{
    if (value.empty())
        return {};
    const int length = WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0)
        return {};
    std::string result(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), length, nullptr, nullptr);
    return result;
}

bool copy_program(const std::filesystem::path& source, const std::filesystem::path& destination)
{
    return CopyFileW(source.c_str(), destination.c_str(), FALSE) && SetFileAttributesW(destination.c_str(), FILE_ATTRIBUTE_NORMAL);
}

bool write_text(const std::filesystem::path& path, std::string_view value)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(value.data(), static_cast<std::streamsize>(value.size()));
    output.close();
    return output.good();
}

std::wstring quote_argument(std::wstring_view value)
{
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (const wchar_t character : value)
    {
        if (character == L'\\')
        {
            ++slashes;
            continue;
        }
        if (character == L'\"')
        {
            result.append(slashes * 2 + 1, L'\\');
            result.push_back(L'\"');
            slashes = 0;
            continue;
        }
        result.append(slashes, L'\\');
        slashes = 0;
        result.push_back(character);
    }
    result.append(slashes * 2, L'\\');
    result.push_back(L'\"');
    return result;
}

bool run_and_wait(const std::filesystem::path& executable, const std::wstring& parameters,
    const std::filesystem::path& workingDirectory)
{
    std::wstring command = quote_argument(executable.wstring()) + L" " + parameters;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
            nullptr, workingDirectory.c_str(), &startup, &process))
    {
        return false;
    }
    CloseHandle(process.hThread);
    const DWORD wait = WaitForSingleObject(process.hProcess, 5 * 60 * 1000);
    DWORD exitCode = ERROR_TIMEOUT;
    if (wait == WAIT_OBJECT_0)
        GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hProcess);
    return wait == WAIT_OBJECT_0 && exitCode == 0;
}

std::optional<std::wstring> read_restart_command(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input)
        return std::nullopt;
    const std::streamsize bytes = input.tellg();
    if (bytes <= static_cast<std::streamsize>(sizeof(wchar_t)) || bytes > 64 * 1024 || bytes % sizeof(wchar_t))
        return std::nullopt;
    input.seekg(0);
    std::wstring command(static_cast<size_t>(bytes) / sizeof(wchar_t), L'\0');
    input.read(reinterpret_cast<char*>(command.data()), bytes);
    if (!input || command.back())
        return std::nullopt;
    command.pop_back();
    return command;
}

bool launch_command(std::wstring command, const std::filesystem::path& workingDirectory)
{
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr,
            workingDirectory.c_str(), &startup, &process))
    {
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

// ------------------------------------------------------------------------------------------
// Content modes
//
// These run standalone, usually under a silent installer, so they never open a dialog and
// never wait on another process: a five-minute WaitForSingleObject is fatal next to a fetch
// that legitimately takes an hour. Everything they know reaches the caller through an exit
// code and content-fetch-result.txt.

constexpr int ContentExitOk = 0;
constexpr int ContentExitFailed = 26;   // the work could not be completed
constexpr int ContentExitUnusable = 27; // the installation cannot be worked on at all

struct ContentSession
{
    ContentPaths::Layout paths;
    ContentManifest::Manifest manifest;
};

void write_content_result(const ContentPaths::Layout& paths, int code, std::string_view message)
{
    // Open-write-close, deliberately: the wizard's poll loop keys off the file's timestamp, and
    // a handle held open across a long fetch does not reliably move it.
    std::error_code error;
    std::filesystem::create_directories(paths.Cache(), error);
    // Keyed rather than positional: the installer parses this, and a bare number on line one is
    // the kind of format that survives exactly until someone adds a field.
    std::string body = "exit=";
    body += std::to_string(code);
    body += "\nmessage=";
    body.append(message);
    body += "\n";
    write_text(paths.FetchResult(), body);
}

// A fetch may be asked to acquire content for a version that is not installed yet - that is the
// whole shape of a fresh install, where the payload has not been written when the download has
// to start. The installer stages the manifest from the Setup payload at a FIXED path under the
// cache and this finds it there; it is never named on a command line, so nothing external can
// nominate what "complete" means. The same holds for the files of the game itself, which an
// installation made from nothing asks for as well.
//
// A commit is the opposite case: it finalises the version that is actually installed, so it
// only ever reads what lies beside that version.
bool open_content_session(const Arguments& arguments, ContentSession& session, std::string& error,
    bool acceptPending)
{
    if (arguments.gameDirectory.empty())
    {
        error = "no game directory was given";
        return false;
    }
    session.paths.root = arguments.gameDirectory;

    bool parsed = false;
    std::filesystem::path game = session.paths.Game();
    if (acceptPending)
    {
        const std::filesystem::path pending = session.paths.PendingManifest();
        std::error_code exists;
        if (std::filesystem::is_regular_file(pending, exists) && !exists)
            parsed = ContentManifest::ParseFile(pending.wstring(), session.manifest, error);
        if (std::filesystem::is_regular_file(session.paths.PendingGame(), exists) && !exists)
            game = session.paths.PendingGame();
    }
    if (!parsed)
        parsed = ContentManifest::ParseFile(session.paths.Manifest().wstring(), session.manifest, error);
    if (!parsed || !ContentManifest::AddGameFile(game, session.manifest, error))
        return false;

    // The same test the engine applies at startup. Without it the two disagree about whether an
    // installation is workable: this program would spend an hour fetching content the game will
    // then refuse to look at.
    if (!session.manifest.ContentIdMatches())
    {
        error = "the content manifest has been modified - its content-id does not match its bundles";
        return false;
    }
    return true;
}

// Reports what would have to happen, and whether there is room to do it. Writes nothing to the
// installation - the installer calls this before it has touched anything.
int content_plan(const Arguments& arguments)
{
    ContentSession session;
    std::string error;
    if (!open_content_session(arguments, session, error, true))
    {
        write_content_result(session.paths, ContentExitUnusable, "content manifest: " + error);
        return ContentExitUnusable;
    }

    ContentResolver::Options options;
    options.verifyHashes = false; // a plan is a stat pass; the fetch verifies what it writes
    ContentResolver::Plan plan;
    if (!ContentResolver::Resolve(session.manifest, session.paths, options, plan, error))
    {
        write_content_result(session.paths, ContentExitUnusable, error);
        return ContentExitUnusable;
    }

    const std::uint64_t required = ContentResolver::RequiredFreeBytes(plan);
    const std::uint64_t free = ContentResolver::FreeBytes(session.paths.root);
    const std::string message = "bundles=" + std::to_string(session.manifest.bundles.size()) +
        " missing=" + std::to_string(plan.jobs.size()) +
        " fetch=" + std::to_string(plan.bytesToFetch) +
        " cached=" + std::to_string(plan.bytesToMove) +
        " required=" + std::to_string(required) +
        " free=" + std::to_string(free);

    // A zero from FreeBytes means "could not determine", which is not the same as "full" and
    // must not fail an install on a volume the API simply would not answer for.
    if (free && free < required)
    {
        write_content_result(session.paths, ContentExitUnusable, "not enough free space; " + message);
        return ContentExitUnusable;
    }
    write_content_result(session.paths, ContentExitOk, message);
    return ContentExitOk;
}

// Downloads everything missing into the cache and verifies it there. Installs nothing: putting
// bytes into the database directory is the commit's job.
int content_fetch(const Arguments& arguments)
{
    ContentSession session;
    std::string error;
    if (!open_content_session(arguments, session, error, true))
    {
        write_content_result(session.paths, ContentExitUnusable, "content manifest: " + error);
        return ContentExitUnusable;
    }

    // Held for the process lifetime. The wizard polls it to tell "still working" from "died
    // without writing a result", which a progress file alone cannot distinguish.
    const HANDLE liveness = CreateMutexW(nullptr, TRUE, ContentPaths::FetchMutexName);
    if (liveness && GetLastError() == ERROR_ALREADY_EXISTS)
    {
        // A fetcher from an earlier attempt is still running. Two of them on one cache collide
        // on the part files - the second finds the first's handles and fails with a write
        // error that says nothing about the cause - so the second one declines instead.
        CloseHandle(liveness);
        write_content_result(session.paths, ContentExitFailed,
            "another content download is still running - wait for it to finish, then try again");
        return ContentExitFailed;
    }

    std::error_code createError;
    std::filesystem::create_directories(session.paths.Cache(), createError);
    write_text(session.paths.Cache() / L"README.txt",
        "Dead Air: Refined keeps downloaded content here while it is being installed.\r\n"
        "It is safe to delete when the game is not running; the files will be fetched again.\r\n");

    std::stop_source cancel;
    std::jthread watchdog;
    if (!arguments.cancelFlag.empty())
    {
        watchdog = std::jthread([&](const std::stop_token& ended)
        {
            while (!ended.stop_requested())
            {
                std::error_code flagError;
                if (std::filesystem::exists(arguments.cancelFlag, flagError))
                {
                    cancel.request_stop();
                    return;
                }
                Sleep(200);
            }
        });
    }

    ContentResolver::Options resolveOptions;
    resolveOptions.verifyHashes = false;
    resolveOptions.cancel = cancel.get_token();
    ContentResolver::Plan plan;
    int code = ContentExitOk;
    std::string message;

    if (!ContentResolver::Resolve(session.manifest, session.paths, resolveOptions, plan, error))
    {
        code = ContentExitUnusable;
        message = error;
    }
    else if (plan.Complete())
    {
        message = "nothing to fetch";
    }
    else
    {
        const std::uint64_t required = ContentResolver::RequiredFreeBytes(plan);
        const std::uint64_t free = ContentResolver::FreeBytes(session.paths.root);
        if (free && free < required)
        {
            code = ContentExitUnusable;
            message = "not enough free space: " + std::to_string(required) + " bytes needed, " +
                std::to_string(free) + " available";
        }
        else
        {
            ContentDownload::Options options;
            options.repo = ContentDownload::AssetsRepository;
            options.qaBaseUrl = ContentDownload::QaBaseUrl();
            options.cancel = cancel.get_token();
            options.onProgress = [&](const ContentDownload::Progress& progress)
            {
                // Written on every tick whether or not a byte moved, and through a temporary so
                // the installer never reads a torn line. The installer's stall detector keys off
                // this file's timestamp, so a heartbeat that only ticked on progress would
                // declare a slow but healthy transfer dead.
                const std::filesystem::path final = session.paths.FetchProgress();
                const std::filesystem::path temporary = final.wstring() + L".tmp";
                if (write_text(temporary, std::to_string(progress.done) + "\t" +
                        std::to_string(progress.total) + "\n"))
                {
                    MoveFileExW(temporary.c_str(), final.c_str(), MOVEFILE_REPLACE_EXISTING);
                }
            };

            const ContentDownload::Result result = ContentDownload::Fetch(plan, session.paths, options);
            if (!result.ok)
            {
                code = ContentExitFailed;
                message = result.error;
            }
            else
            {
                message = "fetched " + std::to_string(result.fetched) + " bytes";
            }
        }
    }

    watchdog = {};

    write_content_result(session.paths, code, message);
    if (liveness)
    {
        ReleaseMutex(liveness);
        CloseHandle(liveness);
    }
    return code;
}

// Moves verified cache files into the database directory and retires what the manifest no
// longer declares. Idempotent: arriving with the work already done is success, not a second
// commit - the game may well have done it already in its own process.
int content_commit(const Arguments& arguments)
{
    ContentSession session;
    std::string error;
    if (!open_content_session(arguments, session, error, false))
    {
        write_content_result(session.paths, ContentExitUnusable, "content manifest: " + error);
        return ContentExitUnusable;
    }

    ContentResolver::Options options;
    options.verifyHashes = false;
    ContentResolver::Plan plan;
    if (!ContentResolver::Resolve(session.manifest, session.paths, options, plan, error))
    {
        write_content_result(session.paths, ContentExitUnusable, error);
        return ContentExitUnusable;
    }
    if (plan.Complete() && plan.obsolete.empty())
    {
        ContentState::ClearLatch(session.paths.Latch());
        write_content_result(session.paths, ContentExitOk, "already complete");
        return ContentExitOk;
    }

    const ContentCommit::Result result = ContentCommit::Run(session.manifest, plan, session.paths, {});
    if (!result.ok)
    {
        write_content_result(session.paths, ContentExitFailed, result.error);
        return ContentExitFailed;
    }

    ContentResolver::CollectCache(session.paths, session.manifest, plan, ContentDownload::CacheCapBytes);
    write_content_result(session.paths, ContentExitOk,
        "installed " + std::to_string(result.installed) + ", retired " + std::to_string(result.demoted));
    return ContentExitOk;
}

// A failed allocation or a file that cannot be reached is a result as well: whoever waits for this program reads the
// file, and an update that is complete goes on.
int content_work(const Arguments& arguments, int (*const mode)(const Arguments&))
{
    try
    {
        return mode(arguments);
    }
    catch (const std::exception& reason)
    {
        write_content_result(ContentPaths::Layout{arguments.gameDirectory}, ContentExitFailed, reason.what());
        return ContentExitFailed;
    }
}

int finish_update(const Arguments& arguments)
{
    if (!wait_for_process(arguments.waitPid))
        return 20;
    const auto command = read_restart_command(arguments.restartCommand);
    if (!command)
        return 21;
    const std::filesystem::path gameDirectory = arguments.cache.parent_path().parent_path().parent_path();
    // The cache holds programs that ran a moment ago, and a real-time scanner still reading one of
    // them is the usual reason it will not go at once. It is the update's leftovers, not the
    // update: one that will not go after a few seconds is left for the next one, and the player
    // gets the restart either way.
    std::error_code error;
    for (unsigned attempt = 0; attempt < 10; ++attempt)
    {
        error.clear();
        std::filesystem::remove_all(arguments.cache, error);
        if (!error)
            break;
        Sleep(500);
    }
    std::filesystem::remove(arguments.cache.parent_path(), error);
    error.clear();
    return launch_command(*command, gameDirectory) ? 0 : 23;
}

bool start_finish_process(const std::filesystem::path& gameDirectory, const std::filesystem::path& cache,
    const std::filesystem::path& restartCommand)
{
    const std::filesystem::path updater = gameDirectory / L"DeadAirUpdater.exe";
    std::wstring parameters = L"--finish --cache " + quote_argument(cache.wstring()) +
        L" --wait-pid " + std::to_wstring(GetCurrentProcessId()) +
        L" --restart-command " + quote_argument(restartCommand.wstring());
    std::wstring command = quote_argument(updater.wstring()) + L" " + parameters;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(updater.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
            nullptr, gameDirectory.c_str(), &startup, &process))
    {
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

int recover(const Arguments& arguments)
{
    if (!wait_for_process(arguments.waitPid))
        return UpdateApply::GameRuns;
    if (!UpdateApply::Recover(arguments.gameDirectory))
        return UpdateApply::NotRecovered;
    return start_finish_process(arguments.gameDirectory, arguments.cache, arguments.restartCommand) ? UpdateApply::Done : UpdateApply::NoRestart;
}

// Refreshes the installed maintenance program and the uninstaller's records. It runs from the cache, so that Inno Setup can
// write its uninstall data; a patch carries it only when it changed, and the one just put in place is the same then.
int run_maintenance(const Arguments& arguments, const std::filesystem::path& cache, const std::filesystem::path& stage)
{
    const std::filesystem::path name = std::filesystem::path(L".dead-air-x64") / L"Dead-Air-Refined-Maintenance.exe";
    const std::filesystem::path maintenance = cache / name.filename();
    std::error_code error;
    if (!copy_program((std::filesystem::is_regular_file(stage / name, error) ? stage : arguments.gameDirectory) / name, maintenance))
        return UpdateApply::NoMaintenance;
    const std::wstring parameters = L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /BACKUP=no /TARGET=" +
        quote_argument(arguments.gameDirectory.wstring()) + L" /LOG=" + quote_argument((cache / L"maintenance.log").wstring());
    return run_and_wait(maintenance, parameters, arguments.gameDirectory) ? UpdateApply::Done : UpdateApply::MaintenanceFailed;
}

int apply_update(const Arguments& arguments)
{
    if (!wait_for_process(arguments.waitPid))
        return UpdateApply::GameRuns;

    const std::filesystem::path control = arguments.gameDirectory / L".dead-air-x64", cache = arguments.archive.parent_path();
    UpdateApply::Update update{arguments.gameDirectory, arguments.archive, wide_to_utf8(arguments.version), wide_to_utf8(arguments.digest),
        UpdateApply::ReadNames(control / L"managed-files.txt"), {L".dead-air-x64/managed-files.txt", L".dead-air-x64/port-version.txt"}};
    if (update.held.empty())
    {
        update.held = UpdateApply::ReadNames(control / L"runtime-files.txt");
        update.held.push_back(L"database/xtra_dead_air_x64.xdb0");
    }
    // Inno Setup may remove files of the update its own table does not name, which are then put in place again.
    if (const int failed = UpdateApply::Run(update, [&](const std::filesystem::path& stage) { return run_maintenance(arguments, cache, stage); }))
        return failed;

    // The manifest under .dead-air-x64 is the new version's now. Committing content here is a fallback, not a dependency: the
    // game normally does this in its own process before arming the update, and arriving with the work already done returns
    // success without touching anything. A failure here is not an update failure: the latch is still set, so the next launch
    // reports an incomplete installation and repairs it.
    if (arguments.commitContent)
    {
        Arguments commit;
        commit.mode = Mode::ContentCommit;
        commit.gameDirectory = arguments.gameDirectory;
        content_work(commit, content_commit);
    }
    return start_finish_process(arguments.gameDirectory, cache, arguments.restartCommand) ? UpdateApply::Done : UpdateApply::NoRestart;
}

std::wstring failure_text(const Arguments& arguments, int code)
{
    const LANGID language = PRIMARYLANGID(GetUserDefaultUILanguage());
    const bool russian = language == LANG_RUSSIAN || language == LANG_UKRAINIAN || language == LANG_BELARUSIAN;
    return utf8_to_wide(UpdateApply::FailureText(arguments.gameDirectory, code, russian));
}
}

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, wchar_t*, int)
{
    const auto arguments = parse_arguments();
    if (!arguments)
    {
        // Parsing failed, so there is no mode to consult - ask the raw command line instead. A
        // malformed content invocation must still fail silently with a code, because the only
        // thing watching it is a poll loop.
        const std::wstring_view line(GetCommandLineW());
        const bool silent = line.find(L"--content-") != std::wstring_view::npos;
        if (!silent)
        {
            MessageBoxW(nullptr, L"Параметры запуска средства обновления недействительны.",
                L"Dead Air: Refined", MB_OK | MB_ICONERROR);
        }
        return 1;
    }

    // The game that started this program holds the name for it already; Setup and older games do not.
    const bool changes = arguments->mode == Mode::Apply || arguments->mode == Mode::Recover;
    const HANDLE working = changes ? CreateMutexA(nullptr, FALSE, UpdateJournal::MutexName) : nullptr;

    int result = 0;
    switch (arguments->mode)
    {
    case Mode::Recover: result = recover(*arguments); break;
    case Mode::Finish: result = finish_update(*arguments); break;
    case Mode::ContentPlan: result = content_work(*arguments, content_plan); break;
    case Mode::ContentFetch: result = content_work(*arguments, content_fetch); break;
    case Mode::ContentCommit: result = content_work(*arguments, content_commit); break;
    default: result = apply_update(*arguments); break;
    }

    // Only the update flow talks to the player through a dialog. A modal box under a silent
    // install or a silent fetch is an invisible hang, not an error message, so the content
    // modes report through their result file and their exit code alone. A check that runs this program says that nobody
    // sits before it the way it says it to the engine.
    const bool unattended = GetEnvironmentVariableW(L"GRIZZLY_UNATTENDED", nullptr, 0) != 0;
    if (result && !unattended && (changes || arguments->mode == Mode::Finish))
    {
        MessageBoxW(nullptr, failure_text(*arguments, result).c_str(), L"Dead Air: Refined",
            MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    }
    if (working)
        CloseHandle(working);
    return result;
}
