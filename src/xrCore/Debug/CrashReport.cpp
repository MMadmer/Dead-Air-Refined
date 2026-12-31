// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Report/Link.h"

#include "xrCore/Debug/CrashReport.h"
#include "xrCore/LocatorAPI.h"
#include "xrCore/Platform/File.h"
#include "xrCore/Platform/Program.h"
#include "xrCore/Platform/System.h"
#include "xrCore/log.h"
#include "xrCore/xrMemory.h"

#include <immintrin.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <thread>

// The game's side of its reports: it keeps the shared memory true while it runs, and asks its reporter.
namespace
{
using namespace Report;

constexpr pcstr HandledCrashMarkerName = "handled-crash-report.txt";
// A reporter that has not answered by then will not: a dump, a hash of the save and a pack take a few seconds.
constexpr u32 AnswerMilliseconds = 60'000;

struct SampleState
{
    u64 tick{};
    Work work;
};

std::atomic_flag contextWriter = ATOMIC_FLAG_INIT;
std::atomic_flag sampleWriter = ATOMIC_FLAG_INIT;
SampleState sampleState;
string_path latestReportPath{};
string_path pendingCrashReportPath{};
// The active renderer's provider (SetGpuMemoryProvider), set once the renderer started.
std::atomic<CrashGpuMemoryProvider> gpu_memory_provider{};

bool s_serves{};
bool s_shared{};

// One thread at a time speaks to the reporter; the rest is of the thread that has the turn.
std::atomic_flag s_turn = ATOMIC_FLAG_INIT;
u32 s_session_number{}; // the question of the running game's report
std::atomic<CrashReporter::Session> s_session{CrashReporter::Session::None};

Block& block()
{
    static Block& shared = []() -> Block& {
        // Without a mapping the game writes for nobody.
        static Block nobodys;
        Block* const both = share_block();
        s_shared = both;
        return both ? *both : nobodys;
    }();
    return shared;
}

template <typename Callback>
void update_context(Callback&& callback)
{
    while (contextWriter.test_and_set(std::memory_order_acquire))
        _mm_pause();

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

// The fs config `-fsltx` names, quoted or not; empty without one. The words of the line stand apart by a space or a zero.
template <typename Letter>
std::basic_string<Letter> fsltx_argument(const std::basic_string_view<Letter> line)
{
    constexpr std::string_view key = "-fsltx";
    const auto apart = [](const Letter letter) { return !letter || letter == ' ' || letter == '\t'; };
    const auto found = std::ranges::search(line, key).begin();
    auto from = std::find_if_not(found == line.end() ? found : found + key.size(), line.end(), apart);
    if (from == line.end())
        return {};
    const Letter quote = *from == '"' || *from == '\'' ? *from++ : Letter{};
    return {from, std::find_if(from, line.end(), [&](const Letter letter) { return quote ? letter == quote : apart(letter); })};
}

// The folder of the fs config `-fsltx` names when it lies outside the application folder (the
// rule of `CLocatorAPI::setup_fs_path`); empty without one, or for one inside it.
std::string fs_config_elsewhere()
{
    using Text = std::filesystem::path::string_type;
    const Text line = Platform::command_line();
    const std::filesystem::path named = fsltx_argument<Text::value_type>(line);
    if (named.empty())
        return {};
    std::error_code error;
    const std::filesystem::path config = std::filesystem::absolute(named, error).parent_path();
    if (error || config.empty())
        return {};
    const std::filesystem::path application = Platform::program_folder();
    if (application.empty() || std::filesystem::equivalent(config, application, error))
        return {};
    return Platform::full_path(Platform::engine_name(config).c_str());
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

std::string read_handled_crash_name()
{
    std::string name;
    std::getline(std::ifstream(Platform::native_path(make_path(HandledCrashMarkerName).c_str())), name);
    return name;
}

bool write_handled_crash_name(std::string_view name)
{
    if (name.empty() || name.size() >= sizeof(string_path))
        return false;

    return !Platform::replace_file(make_path(HandledCrashMarkerName).c_str(), Platform::bytes_of(name), true);
}

xr_string find_pending_crash_report()
{
    std::string newest;
    std::filesystem::file_time_type newest_time{};
    std::error_code error;
    for (const std::filesystem::directory_entry& file : std::filesystem::directory_iterator(Platform::native_path(block().places.reports), error))
    {
        const std::string name = Platform::engine_name(file.path().filename());
        std::error_code unread;
        if (!is_crash_report_name(name) || !file.is_regular_file(unread))
            continue;
        const auto time = file.last_write_time(unread);
        if (newest.empty() || time > newest_time)
        {
            newest = name;
            newest_time = time;
        }
    }
    return newest.empty() || newest == read_handled_crash_name() ? xr_string() : make_path(newest.c_str());
}

class Turn
{
public:
    explicit Turn(const u32 most_milliseconds)
    {
        const u64 until = now_ms() + most_milliseconds;
        while (s_turn.test_and_set(std::memory_order_acquire))
        {
            if (now_ms() >= until)
                return;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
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
bool reporter_stands()
{
    if (reporter_runs())
        return true;
    Block& shared = block();
    if (!s_shared)
        return false;
    // What the one before left unanswered has no report.
    shared.answer.written = false;
    shared.answer.told[0] = 0;
    shared.answered.store(shared.asked.load(std::memory_order_relaxed), std::memory_order_release);
    return start_reporter();
}

// False: the reporter has ended, or it is late.
bool wait_for_answer(const u32 number)
{
    const Block& shared = block();
    const u64 until = now_ms() + AnswerMilliseconds;
    while (shared.answered.load(std::memory_order_acquire) != number)
    {
        const u64 now = now_ms();
        const Sign sign = now < until ? wait_for_reporter(static_cast<u32>(until - now)) : Sign::late;
        if (sign != Sign::given)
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
    if (!reporter_stands())
        return 0;

    note_gpu_memory();
    shared.question = {};
    shared.question.asker = Platform::thread_id();
    shared.question.lock_waits = lock_waits();
    put(shared.question);
    shared.asked.store(before + 1, std::memory_order_release);
    sign_to_reporter();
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
    const std::optional<Post> post = take_post();
    if (!post)
        return false;
    code = serve(*post);
    return true;
}

void CrashReporter::Initialize()
{
    Block& shared = block();
    shared.session_start = now_ms();
    update_context([](RuntimeContext& context)
    {
        copy_text(context.activity, "startup");
        copy_text(context.lastOperation, "startup");
    });

    Places& places = shared.places;
    const std::string folder = Platform::working_folder();
    copy_text(places.working_folder, folder.empty() ? "." : folder.c_str());
    // Before the filesystem is up a run on a config elsewhere reports beside that config, never into the folder it was
    // started from (the installation, for a tool that starts it). Any other start reports into its working folder.
    const std::string config = fs_config_elsewhere();
    copy_text(places.reports, in_folder(config.empty() ? places.working_folder : config.c_str(), "session_reports").c_str());

    SamplePerformance(0.f, 0.f, 0.f);
}

void CrashReporter::Start()
{
    if (!s_serves)
        return;
    const Turn turn(AnswerMilliseconds);
    if (turn && !reporter_stands())
        Msg("! No reporter runs beside the game (%s): a failure starts one", Platform::error_text(Platform::last_error()).c_str());
}

void CrashReporter::Finalize()
{
    const Turn turn(AnswerMilliseconds);
    if (!turn || !reporter_runs())
        return;
    // It finishes the report it is at.
    block().leave.store(true, std::memory_order_release);
    sign_to_reporter();
    part_with_reporter(AnswerMilliseconds);
    settle_session();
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

    const std::string named = fsltx_argument<char>(Core.Params ? Core.Params : "");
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

LogEnd& CrashReporter::LogMemory() { return block().log; }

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

void CrashReporter::SetDevices(const std::span<const CrashDevice> devices)
{
    update_context([devices](RuntimeContext& context)
    {
        context.devices = 0;
        for (const CrashDevice& it : devices.first(std::min(devices.size(), std::size(context.device))))
        {
            AttachedDevice& noted = context.device[context.devices++];
            copy_text(noted.kind, it.kind);
            copy_text(noted.state, it.state);
            noted.used = it.used;
            noted.readings = it.readings;
            noted.events = it.events;
            noted.age_ms = it.age_ms;
            noted.oldest_ms = it.oldest_ms;
        }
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
    const u64 now = now_ms();
    if (sampleState.tick && now - sampleState.tick < 1000)
        return;
    if (sampleWriter.test_and_set(std::memory_order_acq_rel))
        return;

    Work current;
    if (count_work(current))
    {
        const auto [tick, previous] = std::exchange(sampleState, {now, current});
        if (tick)
        {
            const u64 total = current.system - previous.system;
            const u64 idle = current.idle - previous.idle;
            const u64 process = current.game - previous.game;
            const u64 elapsed = now - tick;
            update_context([&](RuntimeContext& context)
            {
                context.systemCpuPercent = total ? 100.f * static_cast<float>(total - idle) / total : 0.f;
                context.processCpuPercent = total ? 100.f * static_cast<float>(process) / total : 0.f;
                context.processReadBytesPerSecond =
                    elapsed ? (current.read_bytes - previous.read_bytes) * 1000 / elapsed : 0;
                context.processWriteBytesPerSecond =
                    elapsed ? (current.written_bytes - previous.written_bytes) * 1000 / elapsed : 0;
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
        question.kind = Kind::Crash;
        question.thread = question.asker;
        question.last_error = last_error;
        question.tell_stack = tell_stack;
        put_failure(question, fault);
    });
}

bool CrashReporter::WriteHang(u32 thread, u64 silent_ms)
{
    return ask_and_wait([=](Question& question)
    {
        question.kind = Kind::Hang;
        question.thread = thread;
        question.silent_ms = silent_ms;
        put_threads(question);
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
        put_threads(question);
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
