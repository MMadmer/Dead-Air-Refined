// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Report/Block.h"
#include "ThreadState.h"

#include "xrCore/Debug/CrashReport.h"
#include "xrCore/LocatorAPI.h"
#include "xrCore/Platform/File.h"
#include "xrCore/Platform/System.h"
#include "xrCore/log.h"
#include "xrCore/xrMemory.h"

#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <string_view>

// The game's side of its reports: it keeps the shared memory true while it runs, and asks its reporter.
namespace
{
using namespace Report;

constexpr pcstr HandledCrashMarkerName = "handled-crash-report.txt";
// A reporter that has not answered by then will not: a dump, a hash of the save and a pack take a few seconds.
constexpr ULONGLONG AnswerMilliseconds = 60'000;

struct SampleState
{
    ULONGLONG tick{};
    ULONGLONG idle{};
    ULONGLONG kernel{};
    ULONGLONG user{};
    ULONGLONG processKernel{};
    ULONGLONG processUser{};
    u64 readBytes{};
    u64 writeBytes{};
};

std::atomic_flag contextWriter = ATOMIC_FLAG_INIT;
std::atomic_flag sampleWriter = ATOMIC_FLAG_INIT;
SampleState sampleState;
string_path latestReportPath{};
string_path pendingCrashReportPath{};
// The active renderer's provider (SetGpuMemoryProvider), set once the renderer started.
std::atomic<CrashGpuMemoryProvider> gpu_memory_provider{};

HANDLE s_mapping{};
bool s_serves{};

// One thread at a time speaks to the reporter; the rest is of the thread that has the turn.
std::atomic_flag s_turn = ATOMIC_FLAG_INIT;
u32 s_session_number{}; // the question of the running game's report
std::atomic<CrashReporter::Session> s_session{CrashReporter::Session::None};
HANDLE s_question{};
HANDLE s_answer{};
std::atomic<HANDLE> s_reporter{};

Block& block()
{
    static Block& shared = []() -> Block& {
        // Without a mapping the game writes for nobody.
        static Block nobodys;
        s_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Block), nullptr);
        void* const view = s_mapping ? MapViewOfFile(s_mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Block)) : nullptr;
        return view ? *static_cast<Block*>(view) : nobodys;
    }();
    return shared;
}

template <typename Callback>
void update_context(Callback&& callback)
{
    while (contextWriter.test_and_set(std::memory_order_acquire))
        YieldProcessor();

    Block& shared = block();
    shared.context_version.fetch_add(1, std::memory_order_acq_rel);
    callback(shared.context);
    shared.context_version.fetch_add(1, std::memory_order_release);
    contextWriter.clear(std::memory_order_release);
}

void copy_context_string(pstr destination, size_t capacity, pcstr value)
{
    copy_text(destination, capacity, value && *value ? value : "unknown");
}

// The figures are the renderer's own, kept in the memory: it asks no driver for them. No lock either, a thread that has
// failed comes by here.
void note_gpu_memory()
{
    const CrashGpuMemoryProvider provider = gpu_memory_provider.load(std::memory_order_acquire);
    Block& shared = block();
    CrashGpuMemory figures;
    if (provider && provider(shared.context.gpuVendorId, shared.context.gpuDeviceId, figures))
        shared.gpu_memory = figures;
}

ULONGLONG file_time_value(const FILETIME& value)
{
    ULARGE_INTEGER result{};
    result.LowPart = value.dwLowDateTime;
    result.HighPart = value.dwHighDateTime;
    return result.QuadPart;
}

// The fs config `-fsltx` names, quoted or not; empty without one.
xr_string fsltx_argument(std::string_view commandLine)
{
    size_t option = commandLine.find("-fsltx");
    if (option == std::string_view::npos)
        return {};

    option += xr_strlen("-fsltx");
    while (option < commandLine.size() && std::isspace(static_cast<unsigned char>(commandLine[option])))
        ++option;
    if (option == commandLine.size())
        return {};

    const char quote = commandLine[option] == '"' || commandLine[option] == '\'' ? commandLine[option++] : '\0';
    size_t end = option;
    while (end < commandLine.size() &&
        (quote ? commandLine[end] != quote : !std::isspace(static_cast<unsigned char>(commandLine[end]))))
    {
        ++end;
    }
    return xr_string(commandLine.substr(option, end - option));
}

// The folder of the program, as `CLocatorAPI::fs_config_elsewhere` takes it.
std::filesystem::path application_folder()
{
    string_path name{};
    const DWORD length = GetModuleFileNameA(nullptr, name, std::size(name));
    if (!length || length >= std::size(name))
        return {};
    return std::filesystem::path(name).parent_path();
}

// The folder of the fs config `-fsltx` names when it lies outside the application folder (the
// rule of `CLocatorAPI::setup_fs_path`); empty without one, or for one inside it.
std::filesystem::path fs_config_elsewhere()
{
    const xr_string fsltx = fsltx_argument(GetCommandLineA());
    if (fsltx.empty())
        return {};
    std::error_code error;
    const std::filesystem::path config = std::filesystem::absolute(fsltx.c_str(), error).parent_path();
    if (error || config.empty())
        return {};
    const std::filesystem::path application = application_folder();
    const bool same = application.empty() || std::filesystem::equivalent(config, application, error) ||
        !xr_stricmp(config.lexically_normal().string().c_str(), application.lexically_normal().string().c_str());
    return same ? std::filesystem::path() : config;
}

bool has_suffix(std::string_view value, std::string_view suffix)
{
    return value.size() >= suffix.size() && value.substr(value.size() - suffix.size()) == suffix;
}

// A hang is offered at the next start like a crash: the player had to kill the game.
bool is_crash_report_name(std::string_view name)
{
    return (name.starts_with(CRASH_PREFIX) || name.starts_with(HANG_PREFIX)) && has_suffix(name, ".zip");
}

std::string_view file_name(pcstr path)
{
    const std::string_view value = path ? path : "";
    const size_t separator = value.find_last_of("\\/");
    return separator == std::string_view::npos ? value : value.substr(separator + 1);
}

xr_string make_path(pcstr name) { return in_folder(block().places.reports, name); }

xr_string read_handled_crash_name()
{
    const xr_string markerPath = make_path(HandledCrashMarkerName);
    HANDLE file = CreateFileA(markerPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return {};

    char value[MAX_PATH]{};
    DWORD read = 0;
    const bool success = ReadFile(file, value, sizeof(value) - 1, &read, nullptr) && read < sizeof(value);
    CloseHandle(file);
    if (!success)
        return {};

    value[read] = '\0';
    return value;
}

bool write_handled_crash_name(std::string_view name)
{
    if (name.empty() || name.size() >= MAX_PATH)
        return false;

    return !Platform::replace_file(make_path(HandledCrashMarkerName).c_str(), Platform::bytes_of(name), true);
}

xr_string find_pending_crash_report()
{
    const xr_string pattern = make_path("dar-report-*.zip");

    WIN32_FIND_DATAA data{};
    HANDLE find = FindFirstFileA(pattern.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return {};

    xr_string newestPath;
    xr_string newestName;
    FILETIME newestWriteTime{};
    do
    {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !is_crash_report_name(data.cFileName))
            continue;
        if (newestPath.empty() || CompareFileTime(&newestWriteTime, &data.ftLastWriteTime) < 0)
        {
            newestPath = make_path(data.cFileName);
            newestName = data.cFileName;
            newestWriteTime = data.ftLastWriteTime;
        }
    }
    while (FindNextFileA(find, &data));
    FindClose(find);

    if (newestName.empty() || newestName == read_handled_crash_name())
        return {};
    return newestPath;
}

bool reporter_runs()
{
    const HANDLE reporter = s_reporter.load(std::memory_order_acquire);
    return reporter && WaitForSingleObject(reporter, 0) == WAIT_TIMEOUT;
}

class Turn
{
public:
    explicit Turn(const ULONGLONG most_milliseconds)
    {
        const ULONGLONG until = GetTickCount64() + most_milliseconds;
        while (s_turn.test_and_set(std::memory_order_acquire))
        {
            if (GetTickCount64() >= until)
                return;
            Sleep(1);
        }
        m_mine = true;
    }
    ~Turn()
    {
        if (m_mine)
            s_turn.clear(std::memory_order_release);
    }
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;

    explicit operator bool() const { return m_mine; }

private:
    bool m_mine{};
};

// The caller has the turn, and may be a thread that ran out of its stack: the long names are not on it.
bool start_reporter()
{
    if (reporter_runs())
        return true;
    if (const HANDLE ended = s_reporter.exchange(nullptr, std::memory_order_acq_rel))
        CloseHandle(ended);

    if (!s_question)
        s_question = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!s_answer)
        s_answer = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Block& shared = block();
    if (!s_mapping || !s_question || !s_answer)
        return false;

    // What the one before left unanswered has no report.
    shared.answer.written = false;
    shared.answer.told[0] = 0;
    shared.answered.store(shared.asked.load(std::memory_order_relaxed), std::memory_order_release);
    ResetEvent(s_question);

    static wchar_t program[32768];
    const DWORD length = GetModuleFileNameW(nullptr, program, static_cast<DWORD>(std::size(program)));
    if (!length || length >= std::size(program))
        return false;

    // It inherits these and nothing else of the game's.
    const HANDLE self = GetCurrentProcess();
    const HANDLE own[]{s_mapping, s_question, s_answer, self};
    HANDLE passed[std::size(own)]{};
    bool ready = true;
    for (size_t i = 0; i < std::size(own); ++i)
        ready = DuplicateHandle(self, own[i], self, &passed[i], 0, TRUE, DUPLICATE_SAME_ACCESS) && ready;

    alignas(16) std::byte list[256];
    SIZE_T list_size = sizeof(list);
    const auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(list);
    if (ready && InitializeProcThreadAttributeList(attributes, 1, 0, &list_size))
    {
        static wchar_t command[std::size(program) + 128];
        swprintf_s(command, L"\"%s\" %hs %llx %llx %llx %llx", program, REPORTER_KEY, reinterpret_cast<u64>(passed[0]),
            reinterpret_cast<u64>(passed[1]), reinterpret_cast<u64>(passed[2]), reinterpret_cast<u64>(passed[3]));

        STARTUPINFOEXW info{};
        info.StartupInfo.cb = sizeof(info);
        info.StartupInfo.dwFlags = STARTF_FORCEOFFFEEDBACK;
        info.lpAttributeList = attributes;
        PROCESS_INFORMATION process{};
        if (UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, passed, sizeof(passed), nullptr, nullptr) &&
            CreateProcessW(program, command, nullptr, nullptr, TRUE,
                EXTENDED_STARTUPINFO_PRESENT | BELOW_NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr, nullptr, &info.StartupInfo, &process))
        {
            CloseHandle(process.hThread);
            s_reporter.store(process.hProcess, std::memory_order_release);
        }
        DeleteProcThreadAttributeList(attributes);
    }
    for (const HANDLE handle : passed)
        if (handle)
            CloseHandle(handle);
    return s_reporter.load(std::memory_order_acquire);
}

// False: the reporter has ended, or it is late.
bool wait_for_answer(const u32 number)
{
    const Block& shared = block();
    const HANDLE signs[]{s_answer, s_reporter.load(std::memory_order_acquire)};
    const ULONGLONG until = GetTickCount64() + AnswerMilliseconds;
    while (shared.answered.load(std::memory_order_acquire) != number)
    {
        const ULONGLONG now = GetTickCount64();
        const DWORD sign = signs[1] && now < until ?
            WaitForMultipleObjects(2, signs, FALSE, static_cast<DWORD>(until - now)) :
            WAIT_TIMEOUT;
        if (sign != WAIT_OBJECT_0)
            return shared.answered.load(std::memory_order_acquire) == number;
    }
    return true;
}

// Notes what became of the running game's report before another answer takes its place.
void settle_session()
{
    const Block& shared = block();
    if (s_session.load(std::memory_order_relaxed) != CrashReporter::Session::Writing)
        return;
    const bool answered = shared.answered.load(std::memory_order_acquire) == s_session_number;
    if (!answered && reporter_runs())
        return;
    const bool written = answered && shared.answer.written;
    if (written)
        copy_text(latestReportPath, shared.answer.path);
    s_session.store(written ? CrashReporter::Session::Written : CrashReporter::Session::Failed, std::memory_order_release);
}

// The number of the question, 0 when there is nobody to ask. The caller has the turn; `put` writes the question. A thread
// that has failed comes by here: nothing is allocated and nothing is logged.
template <typename Put>
u32 ask(Put&& put)
{
    // There is one place for a question and its answer.
    Block& shared = block();
    const u32 before = shared.asked.load(std::memory_order_relaxed);
    if (!wait_for_answer(before) && reporter_runs())
        return 0;
    settle_session();
    if (!start_reporter())
        return 0;

    note_gpu_memory();
    shared.question = {};
    shared.question.asker = GetCurrentThreadId();
    shared.question.lock_waits = lock_waits();
    put(shared.question);
    shared.asked.store(before + 1, std::memory_order_release);
    SetEvent(s_question);
    return before + 1;
}

// Asks and waits for the report. What it found out goes into the log.
template <typename Put>
bool ask_and_wait(Put&& put)
{
    if (!s_serves)
        return false;
    // (Another thread's question comes first, and is answered first.)
    const Turn turn(AnswerMilliseconds);
    const u32 number = turn ? ask(put) : 0;
    if (!number || !wait_for_answer(number))
        return false;

    const Answer& answer = block().answer;
    if (*answer.told)
        Log(answer.told);
    if (answer.written)
    {
        copy_text(latestReportPath, answer.path);
        Msg("* Anonymous diagnostic report saved to %s", answer.path);
    }
    else
        Msg("! Failed to save anonymous diagnostic report");
    return true;
}
} // namespace

xr_string Report::in_folder(pcstr folder, std::string_view name)
{
    xr_string path = folder;
    if (!path.empty() && path.back() != '\\' && path.back() != '/')
        path.push_back('\\');
    path.append(name);
    return path;
}

bool CrashReporter::Serve(int& code)
{
    s_serves = true;
    HANDLE inherited[4]{};
    if (__argc != static_cast<int>(std::size(inherited)) + 2 || std::strcmp(__argv[1], REPORTER_KEY) != 0)
        return false;
    for (size_t i = 0; i < std::size(inherited); ++i)
        inherited[i] = reinterpret_cast<HANDLE>(std::strtoull(__argv[i + 2], nullptr, 16));
    code = serve(inherited[0], inherited[1], inherited[2], inherited[3]);
    return true;
}

void CrashReporter::Initialize()
{
    Block& shared = block();
    shared.session_start = GetTickCount64();
    update_context([](RuntimeContext& context)
    {
        copy_text(context.activity, "startup");
        copy_text(context.lastOperation, "startup");
    });

    Places& places = shared.places;
    if (!GetCurrentDirectoryA(static_cast<DWORD>(std::size(places.working_folder)), places.working_folder))
        copy_text(places.working_folder, ".");
    // Before the filesystem is up a run on a config elsewhere reports beside that config, never into the folder it was
    // started from (the installation, for a tool that starts it). Any other start reports into its working folder.
    const std::filesystem::path config = fs_config_elsewhere();
    copy_text(places.reports, in_folder(config.empty() ? places.working_folder : config.string().c_str(), "session_reports").c_str());

    SamplePerformance(0.f, 0.f, 0.f);
}

void CrashReporter::Start()
{
    if (!s_serves)
        return;
    const Turn turn(AnswerMilliseconds);
    if (turn && !start_reporter())
        Msg("! No reporter runs beside the game (%s): a failure starts one", Platform::error_text(Platform::last_error()).c_str());
}

void CrashReporter::Finalize()
{
    const Turn turn(AnswerMilliseconds);
    if (!turn || !reporter_runs())
        return;
    // It finishes the report it is at.
    const HANDLE reporter = s_reporter.load(std::memory_order_acquire);
    block().leave.store(true, std::memory_order_release);
    SetEvent(s_question);
    WaitForSingleObject(reporter, static_cast<DWORD>(AnswerMilliseconds));
    settle_session();
    s_reporter.store(nullptr, std::memory_order_release);
    CloseHandle(reporter);
    block().leave.store(false, std::memory_order_release);
}

void CrashReporter::OnFilesystemInitialized()
{
    Places& places = block().places;
    const auto note = [](string_path& to, pcstr root, pcstr name)
    {
        string_path path{};
        if (FS.update_path(path, root, name, false) && *path)
            copy_text(to, path);
    };
    note(places.reports, "$app_data_root$", "session_reports");
    note(places.app_data, "$app_data_root$", "");
    note(places.game_data, "$game_data$", "");
    note(places.user_config, "$app_data_root$", "user.ltx");

    const xr_string named = fsltx_argument(Core.Params ? Core.Params : "");
    copy_text(places.fs_config, Platform::full_path(named.empty() ? "fsgame.ltx" : named.c_str()).c_str());
}

void CrashReporter::SetUserConfig(pcstr name)
{
    Places& places = block().places;
    string_path path{};
    if (!std::filesystem::path(name).is_absolute() && FS.update_path(path, "$app_data_root$", name, false))
        name = path;
    copy_text(places.user_config, name);
}

void CrashReporter::SetLogFile(pcstr path)
{
    copy_text(block().places.log, Platform::full_path(path).c_str());
}

void CrashReporter::NoteLogLine(pcstr line)
{
    LogEnd& log = block().log;
    u64 at = log.written.load(std::memory_order_relaxed);
    const auto add = [&log, &at](pcstr bytes, size_t count)
    {
        while (count)
        {
            const size_t place = static_cast<size_t>(at % std::size(log.bytes));
            const size_t part = std::min(count, std::size(log.bytes) - place);
            memcpy(log.bytes + place, bytes, part);
            at += part;
            bytes += part;
            count -= part;
        }
    };
    add(line, xr_strlen(line));
    add("\r\n", 2);
    log.written.store(at, std::memory_order_release);
}

void CrashReporter::SetContent(pcstr state_folder, bool manifest)
{
    Block& shared = block();
    copy_text(shared.places.content_state, state_folder);
    shared.content.manifest = manifest;
    shared.content.archives.store(0, std::memory_order_relaxed);
    shared.content.skipped.store(0, std::memory_order_relaxed);
}

void CrashReporter::NoteArchive(pcstr path, u64 size, u32 time)
{
    Content& content = block().content;
    const u32 index = content.archives.load(std::memory_order_relaxed);
    if (index == std::size(content.archive))
        return;
    Archive& archive = content.archive[index];
    const std::string_view name = file_name(path);
    copy_text(archive.name, name.data());
    archive.size = size;
    archive.time = time;
    content.archives.store(index + 1, std::memory_order_release);
}

void CrashReporter::NoteSkippedBundle(pcstr name)
{
    Content& content = block().content;
    const u32 index = content.skipped.load(std::memory_order_relaxed);
    if (index == std::size(content.skipped_bundle))
        return;
    copy_text(content.skipped_bundle[index], name);
    content.skipped.store(index + 1, std::memory_order_release);
}

void CrashReporter::SetRenderer(pcstr renderer)
{
    update_context([renderer](RuntimeContext& context)
    {
        copy_context_string(context.renderer, std::size(context.renderer), renderer);
    });
}

void CrashReporter::SetGpuMemoryProvider(CrashGpuMemoryProvider provider)
{
    gpu_memory_provider.store(provider, std::memory_order_release);
}

void CrashReporter::SetGpuInfo(pcstr name, u32 vendorId, u32 deviceId, u64 dedicatedBytes, u64 sharedBytes,
    u32 featureLevel, u64 driverVersion)
{
    update_context([=](RuntimeContext& context)
    {
        copy_context_string(context.gpuName, std::size(context.gpuName), name);
        context.gpuVendorId = vendorId;
        context.gpuDeviceId = deviceId;
        context.gpuDedicatedBytes = dedicatedBytes;
        context.gpuSharedBytes = sharedBytes;
        context.gpuFeatureLevel = featureLevel;
        context.gpuDriverVersion = driverVersion;
    });
}

void CrashReporter::SetLocation(pcstr location)
{
    update_context([location](RuntimeContext& context)
    {
        copy_context_string(context.location, std::size(context.location), location);
    });
}

void CrashReporter::SetSavePath(pcstr path)
{
    update_context([path](RuntimeContext& context)
    {
        copy_text(context.savePath, path);
    });
}

void CrashReporter::BeginOperation(pcstr operation)
{
    update_context([operation](RuntimeContext& context)
    {
        copy_context_string(context.activity, std::size(context.activity), operation);
        copy_context_string(context.lastOperation, std::size(context.lastOperation), operation);
    });
}

void CrashReporter::EndOperation()
{
    update_context([](RuntimeContext& context)
    {
        copy_text(context.activity, "runtime");
    });
}

void CrashReporter::UpdateTelemetry(const CrashRuntimeTelemetry& telemetry)
{
    update_context([&telemetry](RuntimeContext& context)
    {
        context.telemetry = telemetry;
    });
}

void CrashReporter::SamplePerformance(float fps, float frameMilliseconds, float renderMilliseconds)
{
    const ULONGLONG now = GetTickCount64();
    if (sampleState.tick && now - sampleState.tick < 1000)
        return;
    if (sampleWriter.test_and_set(std::memory_order_acq_rel))
        return;

    FILETIME idleFile{};
    FILETIME kernelFile{};
    FILETIME userFile{};
    FILETIME processCreation{};
    FILETIME processExit{};
    FILETIME processKernelFile{};
    FILETIME processUserFile{};
    IO_COUNTERS io{};
    const bool sampled = GetSystemTimes(&idleFile, &kernelFile, &userFile) &&
        GetProcessTimes(GetCurrentProcess(), &processCreation, &processExit, &processKernelFile, &processUserFile) &&
        GetProcessIoCounters(GetCurrentProcess(), &io);

    if (sampled)
    {
        SampleState current;
        current.tick = now;
        current.idle = file_time_value(idleFile);
        current.kernel = file_time_value(kernelFile);
        current.user = file_time_value(userFile);
        current.processKernel = file_time_value(processKernelFile);
        current.processUser = file_time_value(processUserFile);
        current.readBytes = io.ReadTransferCount;
        current.writeBytes = io.WriteTransferCount;

        const SampleState previous = sampleState;
        sampleState = current;
        if (previous.tick)
        {
            const u64 total = current.kernel + current.user - previous.kernel - previous.user;
            const u64 idle = current.idle - previous.idle;
            const u64 process = current.processKernel + current.processUser -
                previous.processKernel - previous.processUser;
            const u64 elapsed = current.tick - previous.tick;
            update_context([&](RuntimeContext& context)
            {
                context.systemCpuPercent = total ? 100.f * static_cast<float>(total - idle) / total : 0.f;
                context.processCpuPercent = total ? 100.f * static_cast<float>(process) / total : 0.f;
                context.processReadBytesPerSecond =
                    elapsed ? (current.readBytes - previous.readBytes) * 1000 / elapsed : 0;
                context.processWriteBytesPerSecond =
                    elapsed ? (current.writeBytes - previous.writeBytes) * 1000 / elapsed : 0;
                context.telemetry.fps = fps;
                context.telemetry.frameMilliseconds = frameMilliseconds;
                context.telemetry.renderMilliseconds = renderMilliseconds;

                SessionLoad& load = context.sessionLoad;
                const bool firstSample = !load.samples;
                ++load.samples;
                load.systemCpuTotal += context.systemCpuPercent;
                load.processCpuTotal += context.processCpuPercent;
                load.fpsTotal += fps;
                load.frameMillisecondsTotal += frameMilliseconds;
                load.renderMillisecondsTotal += renderMilliseconds;
                load.readBytesPerSecondTotal += context.processReadBytesPerSecond;
                load.writeBytesPerSecondTotal += context.processWriteBytesPerSecond;
                load.systemCpuMaximum = std::max(load.systemCpuMaximum, context.systemCpuPercent);
                load.processCpuMaximum = std::max(load.processCpuMaximum, context.processCpuPercent);
                load.fpsMinimum = firstSample ? fps : std::min(load.fpsMinimum, fps);
                load.fpsMaximum = std::max(load.fpsMaximum, fps);
                load.frameMillisecondsMaximum = std::max(load.frameMillisecondsMaximum, frameMilliseconds);
                load.renderMillisecondsMaximum = std::max(load.renderMillisecondsMaximum, renderMilliseconds);
                load.readBytesPerSecondMaximum =
                    std::max(load.readBytesPerSecondMaximum, context.processReadBytesPerSecond);
                load.writeBytesPerSecondMaximum =
                    std::max(load.writeBytesPerSecondMaximum, context.processWriteBytesPerSecond);
            });
        }
    }
    sampleWriter.clear(std::memory_order_release);
    note_gpu_memory();
}

bool CrashReporter::WriteCrash(Platform::Fault& fault, bool tell_stack)
{
    const int last_error = Platform::last_error();
    // What the program does until its end has to come from somewhere.
    Memory.release_emergency_reserve();
    return ask_and_wait([&](Question& question)
    {
        const EXCEPTION_POINTERS& exception = Platform::exception_of(fault);
        question.kind = Kind::Crash;
        question.thread = question.asker;
        question.last_error = last_error;
        question.tell_stack = tell_stack;
        question.exception = *exception.ExceptionRecord;
        question.registers = *exception.ContextRecord;
    });
}

bool CrashReporter::WriteHang(u32 thread, u64 silent_ms)
{
    return ask_and_wait([=](Question& question)
    {
        question.kind = Kind::Hang;
        question.thread = thread;
        question.silent_ms = silent_ms;
    });
}

bool CrashReporter::BeginSession()
{
    // The game does not stand still for a report on its way.
    const Turn turn(0);
    const Block& shared = block();
    if (!s_serves || !turn ||
        (shared.answered.load(std::memory_order_acquire) != shared.asked.load(std::memory_order_relaxed) && reporter_runs()))
        return false;
    const CrashRuntimeTelemetry telemetry = shared.context.telemetry;
    SamplePerformance(telemetry.fps, telemetry.frameMilliseconds, telemetry.renderMilliseconds);
    s_session_number = ask([](Question& question)
    {
        question.kind = Kind::Session;
        question.thread = question.asker;
    });
    s_session.store(s_session_number ? Session::Writing : Session::Failed, std::memory_order_release);
    return s_session_number != 0;
}

CrashReporter::Session CrashReporter::GetSession()
{
    if (s_session.load(std::memory_order_acquire) == Session::Writing)
    {
        if (const Turn turn(0); turn)
            settle_session();
        const Session now = s_session.load(std::memory_order_relaxed);
        if (now == Session::Written)
            Msg("* Diagnostic session report saved to %s", latestReportPath);
        else if (now == Session::Failed)
            Msg("! Failed to save diagnostic session report");
    }
    return s_session.load(std::memory_order_relaxed);
}

pcstr CrashReporter::LatestReportPath()
{
    return latestReportPath;
}

pcstr CrashReporter::PendingCrashReportPath()
{
    const xr_string pending = find_pending_crash_report();
    copy_text(pendingCrashReportPath, pending.c_str());
    return pendingCrashReportPath;
}

bool CrashReporter::MarkCrashReportHandled(pcstr reportPath)
{
    const std::string_view name = file_name(reportPath);
    if (!is_crash_report_name(name) || !write_handled_crash_name(name))
        return false;

    if (file_name(pendingCrashReportPath) == name)
        pendingCrashReportPath[0] = '\0';
    return true;
}
