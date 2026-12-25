// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The setup of Dead Air: Refined for Linux (docs/dead-air/LINUX.md). It lies in its package beside `files`, which holds the
// installation as it is laid down, and in an installation, which it repairs and removes. The content, and the game itself where
// none stands, come by the code the Windows setup and the game use (docs/dead-air/CONTENT_BUNDLES.md), in the same order: all is
// downloaded and checked before anything of the installation changes. A copy of it puts in place what the game has fetched itself
// (docs/dead-air/AUTO_UPDATE.md).

#include "xrContentSync/ContentCommit.h"
#include "xrContentSync/ContentDownload.h"
#include "xrContentSync/ContentManifest.h"
#include "xrContentSync/ContentPaths.h"
#include "xrContentSync/ContentResolver.h"
#include "xrContentSync/ContentState.h"
#include "xrContentSync/Platform/Files.h"
#include "xrContentSync/UpdateApply.h"
#include "xrNet/Text.h"

#include <SDL3/SDL_messagebox.h>

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
constexpr std::string_view Program = "xrEngine";
constexpr std::string_view Setup = "dead-air-setup";
constexpr double Gigabyte = 1024.0 * 1024 * 1024;

// What the player reads, by the language of the system.
bool g_russian = false;
std::string_view say(std::string_view english, std::string_view russian) { return g_russian ? russian : english; }

struct Refusal
{
    std::string reason;
};
[[noreturn]] void refuse(std::string_view english, std::string_view russian, std::string_view detail = {})
{
    std::string reason(say(english, russian));
    if (!detail.empty())
        reason += std::format("\n{}", detail);
    throw Refusal{std::move(reason)};
}

// ---- an installation ---------------------------------------------------------------------------------------------------------

// (Beside the paths of ContentPaths::Layout, which every program of the game shares.)
struct Installation
{
    ContentPaths::Layout paths;

    explicit Installation(const fs::path& root)
    {
        paths.root = fs::absolute(root).lexically_normal();
        if (!paths.root.has_filename()) // a slash at its end
            paths.root = paths.root.parent_path();
    }

    fs::path operator/(std::string_view name) const { return paths.root / name; }
    // The files this setup laid down, one a line.
    fs::path Files() const { return paths.Meta() / "linux-files.txt"; }
    fs::path Version() const { return paths.Meta() / "port-version.txt"; }

    bool GameStands() const { return fs::is_regular_file(*this / "fsgame.ltx") && fs::is_regular_file(*this / "database/configs.xdb0"); }
    // Whether the installation answers for the files of the game itself: where no game stands, and again over one it brought.
    bool WholeGame() const { return fs::is_regular_file(paths.Game()) || !GameStands(); }
    bool OfWindows() const { return fs::is_regular_file(*this / "DeadAirUpdater.exe"); }
};

std::string first_line(const fs::path& path)
{
    std::ifstream file(path);
    std::string line;
    std::getline(file, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
        line.pop_back();
    return line;
}

std::set<std::string> lines(const fs::path& path)
{
    std::set<std::string> all;
    std::ifstream file(path);
    for (std::string line; std::getline(file, line);)
        if (!line.empty())
            all.insert(line);
    return all;
}

// Removes a file and the folders it leaves empty; a folder that holds anything else is the player's.
void take(const Installation& where, const fs::path& path)
{
    std::error_code kept;
    fs::remove(path, kept);
    for (fs::path folder = path.parent_path(); folder != where.paths.root && fs::remove(folder, kept); folder = folder.parent_path())
        ;
}

void write(const fs::path& path, std::string_view text)
{
    fs::create_directories(path.parent_path());
    const fs::path fresh = path.native() + ".new";
    ContentFiles::File file(fresh, ContentFiles::File::Open::Create);
    const bool written = file && file.Write(text.data(), text.size()) && file.Flush();
    file.Close();
    if (!written || !ContentFiles::MoveOver(fresh, path))
        refuse("A file could not be written: ", "Не удалось записать файл: ", path.native());
}

// Every running game shares a lock on the file of its program (xr_3da/Platform/Linux/Main.cpp): the whole of it is held here for
// as long as the installation changes, and the folder of its records with it, which stays when the program is replaced.
class Quiet
{
public:
    explicit Quiet(const Installation& where, const std::chrono::steady_clock::time_point until = {})
        : m_held{open((where / Program).c_str(), O_RDONLY | O_CLOEXEC), open(where.paths.Meta().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)}
    {
        for (const int held : m_held)
            while (held >= 0 && flock(held, LOCK_EX | LOCK_NB) != 0)
            {
                if (std::chrono::steady_clock::now() >= until)
                {
                    let_go();
                    refuse("The game is running. Quit it and start the setup again.", "Игра запущена. Закройте её и запустите установщик снова.");
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
    }
    ~Quiet() { let_go(); }
    Quiet(const Quiet&) = delete;
    Quiet& operator=(const Quiet&) = delete;

private:
    void let_go() const
    {
        for (const int held : m_held)
            if (held >= 0)
                close(held);
    }

    int m_held[2];
};

// ---- the terminal ------------------------------------------------------------------------------------------------------------

// Ctrl+C ends a download between two pieces of it, and what has come stays for the next start.
class Interrupts
{
public:
    Interrupts()
    {
        sigemptyset(&m_signals);
        for (const int signal : {SIGINT, SIGTERM, SIGHUP})
            sigaddset(&m_signals, signal);
        pthread_sigmask(SIG_BLOCK, &m_signals, nullptr);
        m_listener = std::jthread([this](const std::stop_token& ended) {
            constexpr timespec nap{0, 200'000'000};
            while (!ended.stop_requested())
                if (sigtimedwait(&m_signals, nullptr, &nap) > 0)
                {
                    if (m_asked.stop_requested())
                        _exit(130); // the second one does not wait
                    m_asked.request_stop();
                }
        });
    }
    std::stop_token token() const { return m_asked.get_token(); }

private:
    sigset_t m_signals{};
    std::stop_source m_asked;
    std::jthread m_listener;
};

class Bar
{
public:
    void show(const ContentDownload::Progress& progress)
    {
        const std::scoped_lock lock(m_lock);
        const auto now = std::chrono::steady_clock::now();
        const std::chrono::duration<double> passed = now - m_shown;
        if (passed.count() < 0.5 && progress.done < progress.total)
            return;
        if (progress.planning)
            print(std::string(say("Working out what to download...", "Определяется, что нужно загрузить...")));
        else
        {
            const double speed = m_done && progress.done > *m_done ? double(progress.done - *m_done) / passed.count() : 0.0;
            m_speed = m_speed > 0.0 ? m_speed * 0.8 + speed * 0.2 : speed;
            m_done = progress.done;
            const int percent = progress.total ? int(100.0 * double(progress.done) / double(progress.total)) : 100;
            print(std::format("[{:<30}] {:3d}%  {:.2f} / {:.2f} {}  {:.1f} {}", std::string(size_t(percent * 30 / 100), '#'), percent,
                double(progress.done) / Gigabyte, double(progress.total) / Gigabyte, say("GB", "ГБ"), m_speed / (1024.0 * 1024),
                say("MB/s", "МБ/с")));
        }
        m_shown = now;
    }
    void end()
    {
        const std::scoped_lock lock(m_lock);
        if (std::exchange(m_open, false))
            std::cout << std::endl;
    }

private:
    void print(const std::string& line)
    {
        // A terminal draws over the line; a file gets one line in ten seconds.
        static const bool terminal = isatty(STDOUT_FILENO);
        if (terminal)
            std::cout << "\r\033[K" << line << std::flush;
        else if (std::chrono::steady_clock::now() - m_written > std::chrono::seconds(10))
        {
            m_written = std::chrono::steady_clock::now();
            std::cout << line << std::endl;
        }
        m_open = terminal;
    }

    std::mutex m_lock;
    std::chrono::steady_clock::time_point m_shown{}, m_written{};
    std::optional<std::uint64_t> m_done;
    double m_speed = 0.0;
    bool m_open = false;
};

bool g_agreed = false; // --yes

bool asked(std::string_view question)
{
    if (g_agreed)
        return true;
    std::cout << question << say(" [y/N] ", " [д/Н] ") << std::flush;
    std::string answer;
    if (!std::getline(std::cin, answer))
        return false;
    return answer.starts_with('y') || answer.starts_with('Y') || answer.starts_with("д") || answer.starts_with("Д");
}

// ---- the content -------------------------------------------------------------------------------------------------------------

ContentManifest::Manifest manifest_of(const fs::path& manifest, const fs::path& game)
{
    ContentManifest::Manifest wanted;
    std::string error;
    if (!ContentManifest::ParseFile(manifest, wanted, error) || !ContentManifest::AddGameFile(game, wanted, error))
        refuse("The list of the content cannot be read: ", "Не удалось прочитать список контента: ", error);
    if (!wanted.ContentIdMatches())
        refuse("The list of the content was changed. Download the package again.", "Список контента изменён. Загрузите пакет заново.");
    return wanted;
}

ContentResolver::Plan plan_of(const ContentManifest::Manifest& wanted, const Installation& where, bool every_byte, const std::stop_token& stop)
{
    ContentResolver::Options options;
    options.verifyHashes = every_byte;
    options.trustCache = !every_byte;
    options.checkGame = every_byte;
    options.cancel = stop;
    ContentResolver::Plan plan;
    std::string error;
    if (!ContentResolver::Resolve(wanted, where.paths, options, plan, error))
        refuse("The installation cannot be checked: ", "Не удалось проверить установку: ", error);
    return plan;
}

// Into the cache of the installation, where nothing uses it yet.
void download(const ContentResolver::Plan& plan, const Installation& where, const std::stop_token& stop)
{
    if (plan.Complete())
        return;
    const std::uint64_t needed = ContentResolver::RequiredFreeBytes(plan), free = ContentResolver::FreeBytes(where.paths.root);
    if (free && free < needed)
        refuse("There is not enough room on the disk.", "На диске недостаточно места.",
            std::format("{} {:.1f} {}, {} {:.1f} {}", say("Needed:", "Нужно:"), double(needed) / Gigabyte, say("GB", "ГБ"),
                say("free:", "свободно:"), double(free) / Gigabyte, say("GB", "ГБ")));

    std::cout << std::format("{} {:.2f} {}\n", say("To download:", "Загрузка:"), double(plan.bytesToFetch) / Gigabyte, say("GB", "ГБ"));
    Bar bar;
    std::ofstream log(where.paths.Meta() / "setup.log", std::ios::app);
    std::mutex log_lock;
    ContentDownload::Options options;
    options.repo = ContentDownload::AssetsRepository;
    options.qaBaseUrl = ContentDownload::QaBaseUrl();
    options.cancel = stop;
    options.onProgress = [&](const ContentDownload::Progress& progress) { bar.show(progress); };
    options.onLog = [&](const std::string& line) {
        const std::scoped_lock lock(log_lock);
        log << line << '\n';
    };
    const ContentDownload::Result result = ContentDownload::Fetch(plan, where.paths, options);
    bar.end();
    if (stop.stop_requested())
        refuse("Stopped. What was downloaded stays: start the setup again to go on.",
            "Остановлено. Загруженное сохранено: запустите установщик снова, чтобы продолжить.");
    if (!result.ok)
        refuse("The download did not finish. Start the setup again to go on.",
            "Загрузка не завершена. Запустите установщик снова, чтобы продолжить.", result.error);
}

void commit(const ContentManifest::Manifest& wanted, const Installation& where)
{
    const ContentResolver::Plan plan = plan_of(wanted, where, false, {});
    if (!plan.Complete() || !plan.obsolete.empty())
    {
        const ContentCommit::Result result = ContentCommit::Run(wanted, plan, where.paths, {});
        if (!result.ok)
            refuse("The content was not put in its place. Start the setup again to go on.",
                "Контент не удалось установить. Запустите установщик снова, чтобы продолжить.", result.error);
        ContentResolver::CollectCache(where.paths, wanted, plan, ContentDownload::CacheCapBytes);
    }
    ContentState::ClearLatch(where.paths.Latch());
}

// ---- the menu of the desktop -------------------------------------------------------------------------------------------------

fs::path menu_entry()
{
    const std::string data = ContentFiles::Variable("XDG_DATA_HOME");
    const fs::path base = data.empty() ? fs::path(ContentFiles::Variable("HOME")) / ".local/share" : fs::path(data);
    return base / "applications/dead-air-refined.desktop";
}

// A path of an entry's Exec line: in quotes, what is special inside of them escaped (Desktop Entry Specification).
std::string quoted(const fs::path& path)
{
    std::string out = "\"";
    for (const char c : path.native())
    {
        if (strchr("\"`$\\", c))
            out += c == '\\' ? "\\\\\\" : "\\\\";
        out += c;
        if (c == '%')
            out += '%';
    }
    return out + "\"";
}

void write_menu_entry(const Installation& where)
{
    const fs::path& root = where.paths.root;
    write(menu_entry(),
        std::format("[Desktop Entry]\nType=Application\nName=Dead Air: Refined\nExec={}\nPath={}\nIcon={}\nCategories=Game;\nTerminal=false\n",
            quoted(root / Program), root.native(), (root / ".dead-air-x64/dead-air-refined.png").native()));
}

// The libraries of the system the game asks for and does not find, by the loader's own word.
std::string missing_libraries(const fs::path& program)
{
    std::string command = "LD_TRACE_LOADED_OBJECTS=1 '";
    for (const char c : program.native())
        command += c == '\'' ? std::string("'\\''") : std::string(1, c);
    std::string missing;
    if (FILE* const answer = popen((command + "' 2>/dev/null").c_str(), "r"))
    {
        char line[4096];
        while (fgets(line, sizeof(line), answer))
            if (const std::string_view row = line; row.contains("not found"))
                missing += std::format("  {}\n", row.substr(row.find_first_not_of(" \t"), row.find(" =>") - row.find_first_not_of(" \t")));
        pclose(answer);
    }
    return missing;
}

// ---- what the setup does -----------------------------------------------------------------------------------------------------

// Whether a folder is free for a game: it holds nothing, or only what a removed or an interrupted installation leaves and what a
// player keeps beside the game.
bool folder_is_free(const fs::path& folder)
{
    static const std::set<std::string> kept{".dead-air-x64", "appdata", "database", "gamedata", "modules", "mods", "MODS"};
    std::error_code none;
    return std::ranges::all_of(fs::directory_iterator(folder, none), [](const fs::directory_entry& entry) { return kept.contains(entry.path().filename()); });
}

void check_folder(const Installation& where, const std::string& version)
{
    if (where.WholeGame() && !fs::is_regular_file(where.paths.Game()) && !folder_is_free(where.paths.root))
        refuse("There is no Dead Air in this folder, but there are other files. Name the folder of Dead Air 0.98b or an empty one.",
            "В этой папке нет Dead Air, но есть другие файлы. Укажите папку Dead Air 0.98b или пустую папку.");
    // The two systems' programs share the content and the scripts of one version.
    if (where.OfWindows() && first_line(where.Version()) != version)
        refuse("This folder holds another version of Dead Air: Refined for Windows. Update it there first, or name another folder.",
            "В этой папке установлена другая версия Dead Air: Refined для Windows. Сначала обновите её или укажите другую папку.");
}

void install(const fs::path& package, const Installation& where, const std::stop_token& stop)
{
    const fs::path files = package / "files";
    const Installation from(files);
    const std::string version = first_line(from.Version());
    check_folder(where, version);

    const Quiet quiet(where);
    const bool whole = where.WholeGame();
    const ContentManifest::Manifest wanted = manifest_of(from.paths.Manifest(), whole ? package / "game-files.txt" : fs::path());
    fs::create_directories(where.paths.Cache());
    download(plan_of(wanted, where, false, stop), where, stop);

    // From here on the installation changes. The mark says so to the game, which repairs what a cut leaves.
    std::cout << say("Installing...", "Установка...") << std::endl;
    if (!ContentState::WriteLatch(where.paths.Latch(), version, ContentState::Reason::InstallCommit))
        refuse("The installation cannot be written to: ", "Нет доступа на запись в папку установки: ", where.paths.root.native());
    if (whole)
        fs::copy_file(package / "game-files.txt", where.paths.Game(), fs::copy_options::overwrite_existing);

    const std::set<std::string> fresh = lines(from.Files());
    for (const std::string& old : lines(where.Files()))
        if (!fresh.contains(old))
            take(where, where / old);

    // One step a file, the program last: until then a game that is started is the one before.
    const auto lay = [&](const fs::path& source, const std::string& name) {
        const fs::path target = where / name, next = target.native() + ".new";
        fs::create_directories(target.parent_path());
        fs::copy_file(source, next, fs::copy_options::overwrite_existing);
        if (!ContentFiles::MoveOver(next, target))
            refuse("A file could not be written: ", "Не удалось записать файл: ", target.native());
    };
    for (const std::string& name : fresh)
        if (name != Program && name != Setup)
            lay(files / name, name);
    if (const fs::path itself = fs::read_symlink("/proc/self/exe"); !fs::equivalent(itself.parent_path(), where.paths.root))
        lay(itself, std::string(Setup));
    lay(files / Program, std::string(Program));

    UpdateApply::Forget(where.paths.root);
    fs::create_directories(where / "appdata/savedgames");
    commit(wanted, where);
    write_menu_entry(where);
    std::cout << say("Done. The game is in the menu of the system, or start ", "Готово. Игра есть в меню системы, либо запустите ")
              << (where / Program) << std::endl;
    if (const std::string missing = missing_libraries(where / Program); !missing.empty())
        std::cout << say("The system has no libraries the game asks for. Install them:",
                         "В системе нет библиотек, нужных игре. Установите их:")
                  << '\n' << missing << std::flush;
}

void repair(const Installation& where, const std::stop_token& stop)
{
    if (!fs::is_regular_file(where.paths.Manifest()))
        refuse("There is no Dead Air: Refined in this folder.", "В этой папке нет Dead Air: Refined.");
    const Quiet quiet(where);
    std::cout << say("Checking every file of the content...", "Проверка всех файлов контента...") << std::endl;
    const ContentManifest::Manifest wanted = manifest_of(where.paths.Manifest(), where.paths.Game());
    const ContentResolver::Plan plan = plan_of(wanted, where, true, stop);
    if (stop.stop_requested())
        refuse("Stopped.", "Остановлено.");
    if (plan.Complete())
        std::cout << say("Everything is in order.", "Всё в порядке.") << std::endl;
    else
    {
        download(plan, where, stop);
        // What is there with other bytes is written over: the plan that found it out goes on.
        const ContentCommit::Result result = ContentCommit::Run(wanted, plan_of(wanted, where, true, {}), where.paths, {});
        if (!result.ok)
            refuse("The content was not put in its place: ", "Контент не удалось установить: ", result.error);
        std::cout << std::format("{} {}\n", say("Files brought back:", "Восстановлено файлов:"), result.installed);
    }
    ContentState::ClearLatch(where.paths.Latch());
    write_menu_entry(where);
}

// What the installation brought, and nothing else: saves, modules and mods stay.
void remove(const Installation& where)
{
    if (!fs::is_regular_file(where.Files()))
        refuse("There is no Dead Air: Refined for Linux in this folder.", "В этой папке нет Dead Air: Refined для Linux.");
    if (!asked(std::format("{} {}", say("Remove Dead Air: Refined? Saves, modules and mods stay. Folder:",
                                       "Удалить Dead Air: Refined? Сохранения, модули и моды останутся. Папка:"),
            where.paths.root.native())))
        return;

    const Quiet quiet(where);
    // Through a link it would be the content of another installation.
    const bool shared = where.OfWindows() || fs::is_symlink(where.paths.Database());
    const std::set<std::string> laid = lines(where.Files());
    std::error_code none;
    if (!shared)
    {
        // (The list of the content goes with the files below: the content first.)
        ContentManifest::Manifest had;
        std::string error;
        if (ContentManifest::ParseFile(where.paths.Manifest(), had, error) && ContentManifest::AddGameFile(where.paths.Game(), had, error))
            for (const ContentManifest::Bundle& file : had.bundles)
                take(where, file.OfGame() ? where / file.place : where.paths.Database() / file.name);
        std::vector<fs::path> left;
        for (const fs::directory_entry& entry : fs::directory_iterator(where.paths.Database(), none))
            if (ContentManifest::IsBundleName(ContentManifest::PlainName(entry.path())))
                left.push_back(entry.path());
        for (const fs::path& file : left)
            take(where, file);
        fs::remove_all(where.paths.Cache(), none);
        for (const fs::path& record : {where.paths.State(), where.paths.Latch(), where.paths.Game(), where.paths.Meta() / "setup.log"})
            take(where, record);
    }
    UpdateApply::Forget(where.paths.root);
    fs::remove_all(where.paths.Meta() / "update-cache", none);
    take(where, where.paths.Meta() / "patch-rejected.txt");
    for (const std::string& name : laid)
        // The programs of Windows run by the rest.
        if (!shared || !name.contains('/') || name.starts_with(".dead-air-x64/dead-air-refined"))
            take(where, where / name);
    // (Where nothing was ever saved.)
    take(where, where / "appdata/savedgames/none");
    fs::remove(menu_entry(), none);
    fs::remove(where.paths.root, none);
    std::cout << say("Removed.", "Удалено.") << std::endl;
}

// ---- an update the game has fetched ------------------------------------------------------------------------------------------
// The game starts a copy of this program out of its cache and ends (xrServices/UpdaterProgram.cpp). The copy puts the update in
// place, or the files as they were before one that was cut off, and starts the game again.

struct Order
{
    fs::path archive, root, restart;
    std::string version, digest;
    int game = 0;
    bool recover = false;
};

std::optional<Order> order_of(const std::span<char* const> arguments)
{
    Order order;
    const auto value_of = [&](const std::string_view name) -> std::string_view
    {
        const auto named = std::ranges::find(arguments, name, [](const char* word) { return std::string_view(word); });
        return arguments.end() - named > 1 ? std::string_view(named[1]) : std::string_view();
    };
    order.recover = std::ranges::contains(arguments, std::string_view("--recover"), [](const char* word) { return std::string_view(word); });
    order.archive = value_of("--archive");
    order.root = value_of("--game-dir");
    order.restart = value_of("--restart-command");
    order.version = value_of("--version");
    order.digest = value_of("--digest");
    const bool whole = Net::ReadNumber(value_of("--wait-pid"), order.game) && order.game > 0 && !order.root.empty() && !order.restart.empty() &&
        (order.recover || (!order.archive.empty() && !order.version.empty() && !order.digest.empty()));
    return whole ? std::optional(std::move(order)) : std::nullopt;
}

bool ended(const int game, const std::chrono::steady_clock::time_point until)
{
    const int process = static_cast<int>(syscall(SYS_pidfd_open, game, 0));
    if (process < 0)
        return errno == ESRCH;
    pollfd waited{process, POLLIN, 0};
    int answer;
    do
        answer = poll(&waited, 1, static_cast<int>(std::max<std::int64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count(), 0)));
    while (answer < 0 && errno == EINTR);
    close(process);
    return answer > 0;
}

// By the words it was started with, in a session of its own.
bool start_game(const Installation& where, const std::string& line)
{
    std::vector<char*> words;
    for (std::size_t at = 0; at < line.size(); at += strlen(line.c_str() + at) + 1)
        words.push_back(const_cast<char*>(line.c_str() + at));
    // (The word that would stand for the zero at the end of the last one.)
    if (words.size() > 1 && !*words.back())
        words.pop_back();
    words.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addchdir_np(&actions, where.paths.root.c_str());
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID);
    pid_t game;
    const bool started = words.front() && !posix_spawn(&game, (where / Program).c_str(), &actions, &attributes, words.data(), environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    return started;
}

int bring_up(const Order& order)
{
    // The name the game gave along (Platform::SharedName) is held until this program ends, and not by the game it starts.
    close_range(3, ~0u, CLOSE_RANGE_CLOEXEC);
    const Installation where(order.root);
    std::string missing;
    const auto work = [&]
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(5);
        if (!ended(order.game, until))
            return int(UpdateApply::GameRuns);
        const Quiet quiet(where, until);
        if (order.recover)
            return int(UpdateApply::Recover(where.paths.root) ? UpdateApply::Done : UpdateApply::NotRecovered);
        // A version that asks for a library this system lacks would not start: it is taken back.
        const int code = UpdateApply::Run({where.paths.root, order.archive, order.version, order.digest, UpdateApply::ReadNames(where.Files()), {}},
            [&](const fs::path&) {
                missing = missing_libraries(where / Program);
                return int(missing.empty() ? UpdateApply::Done : UpdateApply::NotStartable);
            });
        // (The game says what is left of the content, and brings it.)
        if (code == UpdateApply::Done)
            try
            {
                commit(manifest_of(where.paths.Manifest(), where.paths.Game()), where);
            }
            catch (const Refusal&)
            {
            }
        return code;
    };

    int code;
    std::string reason;
    try
    {
        code = work();
    }
    catch (const Refusal& refusal)
    {
        code = UpdateApply::GameRuns;
        reason = refusal.reason;
    }
    if (code == UpdateApply::Done)
    {
        std::ifstream file(order.restart, std::ios::binary);
        const std::string line{std::istreambuf_iterator<char>(file), {}};
        std::error_code kept;
        fs::remove_all(order.restart.parent_path(), kept);
        fs::remove(order.restart.parent_path().parent_path(), kept);
        if (start_game(where, line))
            return code;
        code = UpdateApply::NoRestart;
    }
    if (reason.empty())
        reason = UpdateApply::FailureText(where.paths.root, code, g_russian);
    if (!missing.empty())
        reason += std::format("\n\n{}\n{}", say("The system has no libraries the new version asks for. Install them:",
            "В системе нет библиотек, нужных новой версии. Установите их:"), missing);
    std::cerr << reason << std::endl;
    if (ContentFiles::Variable("GRIZZLY_UNATTENDED").empty())
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Dead Air: Refined", reason.c_str(), nullptr);
    return code;
}

fs::path chosen_folder(const fs::path& usual)
{
    if (g_agreed)
        return usual;
    std::cout << say("Folder of Dead Air 0.98b, or an empty one for the whole game", "Папка Dead Air 0.98b либо пустая папка для установки всей игры")
              << "\n[" << usual.native() << "]: " << std::flush;
    std::string answer;
    if (!std::getline(std::cin, answer))
        refuse("No folder was named.", "Папка не указана.");
    if (answer.empty())
        return usual;
    if (answer.starts_with("~/"))
        answer.replace(0, 1, ContentFiles::Variable("HOME"));
    return answer;
}

int run(const std::span<char* const> arguments)
{
    for (const char* const name : {"LC_ALL", "LC_MESSAGES", "LANG"})
        if (const std::string language = ContentFiles::Variable(name); !language.empty())
        {
            g_russian = language.starts_with("ru");
            break;
        }

    if (const std::optional<Order> order = order_of(arguments))
        return bring_up(*order);

    enum class Work
    {
        Usual,
        Repair,
        Remove
    } work = Work::Usual;
    std::optional<fs::path> named;
    for (const std::string_view argument : arguments)
    {
        if (argument == "--yes")
            g_agreed = true;
        else if (argument == "--repair")
            work = Work::Repair;
        else if (argument == "--remove")
            work = Work::Remove;
        else if (argument.starts_with('-') || named)
        {
            std::cout << say("dead-air-setup [folder]            installs, or updates what is there\n"
                             "dead-air-setup --repair [folder]   checks every file of the content and brings back what is wrong\n"
                             "dead-air-setup --remove [folder]   removes the game; saves, modules and mods stay\n"
                             "  --yes                            asks nothing\n",
                "dead-air-setup [папка]            установка или обновление\n"
                "dead-air-setup --repair [папка]   проверка всех файлов контента и восстановление повреждённых\n"
                "dead-air-setup --remove [папка]   удаление игры; сохранения, модули и моды остаются\n"
                "  --yes                           не задавать вопросов\n");
            return argument == "--help" || argument == "-h" ? 0 : 2;
        }
        else
            named = argument;
    }

    // In an installation it stands beside the game; in a package beside the files.
    const fs::path here = fs::read_symlink("/proc/self/exe").parent_path();
    const bool package = fs::is_directory(here / "files");
    const Interrupts interrupts;
    if (work == Work::Usual && package)
        install(here, Installation(named ? *named : chosen_folder(fs::path(ContentFiles::Variable("HOME")) / "Games/Dead Air Refined")), interrupts.token());
    else
    {
        if (!named && package)
            refuse("Name the folder of the game.", "Укажите папку игры.");
        const Installation where(named.value_or(here));
        work == Work::Remove ? remove(where) : repair(where, interrupts.token());
    }
    return 0;
}
} // namespace

int main(const int count, char* arguments[])
{
    try
    {
        return run({arguments + 1, size_t(count - 1)});
    }
    catch (const Refusal& refusal)
    {
        std::cerr << refusal.reason << std::endl;
    }
    catch (const std::exception& reason)
    {
        std::cerr << say("The setup stopped: ", "Установка прервана: ") << reason.what() << std::endl;
    }
    return 1;
}
