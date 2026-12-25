// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Debug/Report/Link.h"

#include "../ThreadState.h"
#include "Game.h"

#include "xrCore/Platform/Program.h"
#include "xrCore/Platform/Thread.h"

#include <array>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iterator>

#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/wait.h>

// The memory is a file without a name, the signs are two counters, and each process holds a descriptor of the other. The
// reporter is a child of the game and inherits the four; no other program the game starts does.
namespace Report
{
namespace
{
int s_memory = -1;
int s_question = -1;
int s_answer = -1;
int s_game = -1; // of the game itself, for its reporter
Block* s_block{};
std::atomic<int> s_reporter{-1};
pid_t s_reporter_id{};

int open_process(const pid_t id) { return static_cast<int>(syscall(SYS_pidfd_open, id, 0)); }

void sign(const int counter)
{
    const u64 one = 1;
    while (write(counter, &one, sizeof(one)) < 0 && errno == EINTR)
        ;
}

// A sign that was given is taken down.
Sign wait_for(const int counter, const int process, const u32 milliseconds)
{
    const u64 until = now_ms() + milliseconds;
    for (;;)
    {
        pollfd signs[]{{counter, POLLIN, 0}, {process, POLLIN, 0}};
        const u64 now = now_ms();
        const int left = milliseconds == Platform::kForever ? -1 : static_cast<int>(until > now ? until - now : 0);
        const int found = poll(signs, std::size(signs), left);
        if (found < 0 && errno == EINTR)
            continue;
        if (found == 0)
            return Sign::late;
        u64 count;
        if (found > 0 && signs[0].revents & POLLIN && read(counter, &count, sizeof(count)) == sizeof(count))
            return Sign::given;
        return Sign::ended;
    }
}

void forget_reporter()
{
    const int reporter = s_reporter.exchange(-1, std::memory_order_acq_rel);
    if (reporter < 0)
        return;
    close(reporter);
    waitpid(s_reporter_id, nullptr, WNOHANG);
}

// The child borrows the memory of the game until it is the other program, so it may do no more than call the system.
[[noreturn]] void become_reporter(char* const* const words, const sigset_t& signals)
{
    for (int number = 1; number < NSIG; ++number)
        signal(number, SIG_DFL);
    sigprocmask(SIG_SETMASK, &signals, nullptr);
    // It outlives what ends the game's terminal.
    setsid();
    for (const int inherited : {s_memory, s_question, s_answer, s_game})
        fcntl(inherited, F_SETFD, 0);
    execve("/proc/self/exe", words, environ);
    _exit(EXIT_FAILURE);
}

// Who waits for whom. A lock may go while this looks at it, so it is read as another process would read it.
u32 lock_owner_of(const LockWait* const table, const u32 thread)
{
    for (size_t i = 0; table && i < LOCK_WAITS; ++i)
    {
        const void* const at = table[i].owner.load(std::memory_order_relaxed);
        if (table[i].thread.load(std::memory_order_relaxed) != thread || !at)
            continue;
        u32 owner = 0;
        const iovec to{&owner, sizeof(owner)}, from{const_cast<void*>(at), sizeof(owner)};
        if (process_vm_readv(getpid(), &to, 1, &from, 1, 0) == sizeof(owner) && owner != thread)
            return owner;
    }
    return 0;
}

int call_of(const std::string& folder)
{
    std::string word;
    if (!(std::ifstream(folder + "/syscall") >> word))
        return ToldThread::UNKNOWN;
    return word == "running" ? ToldThread::RUNS : std::atoi(word.c_str());
}

void put_state(ToldThread& told, const Platform::ThreadState& state)
{
    std::memcpy(&told.registers, &state.registers.uc_mcontext.gregs, sizeof(told.registers));
    // The handler's own calls come before the place the thread is at.
    void* const* const end = state.frames + state.count;
    void* const* const first = std::find(state.frames, end, reinterpret_cast<void*>(Platform::instruction_of(state)));
    void* const* const from = first == end ? state.frames : first;
    told.count = static_cast<int>(std::min<ptrdiff_t>(end - from, std::size(told.frames)));
    std::copy_n(from, told.count, told.frames);
}

// The kernel's account of a process that has ended, as linux/pidfd.h has it since 6.15.
struct ProcessEnd
{
    u64 mask;
    u64 control_group;
    u32 ids[11];
    s32 code;
};
static_assert(sizeof(ProcessEnd) == 64);
constexpr u64 kAskEnd = 1 << 3;
constexpr unsigned long kGetInfo = _IOWR(0xFF, 11, ProcessEnd);
} // namespace

Block* share_block()
{
    s_memory = memfd_create("dead-air-report", MFD_CLOEXEC);
    if (s_memory < 0 || ftruncate(s_memory, sizeof(Block)))
        return nullptr;
    void* const memory = mmap(nullptr, sizeof(Block), PROT_READ | PROT_WRITE, MAP_SHARED, s_memory, 0);
    s_block = memory == MAP_FAILED ? nullptr : static_cast<Block*>(memory);
    return s_block;
}

bool reporter_runs()
{
    pollfd reporter{s_reporter.load(std::memory_order_acquire), POLLIN, 0};
    return reporter.fd >= 0 && poll(&reporter, 1, 0) == 0;
}

bool start_reporter()
{
    forget_reporter();
    if (s_question < 0)
        s_question = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (s_answer < 0)
        s_answer = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (s_game < 0)
        s_game = open_process(getpid());
    if (!s_block || s_question < 0 || s_answer < 0 || s_game < 0)
        return false;
    u64 old;
    [[maybe_unused]] const ssize_t cleared = read(s_question, &old, sizeof(old));

    static char name[] = "/proc/self/exe";
    static char key[32];
    static char numbers[5][16];
    copy_text(key, REPORTER_KEY);
    const int passed[]{s_memory, s_question, s_answer, s_game, getpid()};
    char* words[std::size(passed) + 3]{name, key};
    for (size_t i = 0; i < std::size(passed); ++i)
    {
        std::snprintf(numbers[i], sizeof(numbers[i]), "%d", passed[i]);
        words[i + 2] = numbers[i];
    }

    // Not `fork`: the thread may have failed with a lock of the heap held, and the memory of a game is long to copy.
    sigset_t all, before;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &before);
    const pid_t child = vfork();
    if (child == 0)
        become_reporter(words, before);
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    if (child < 0)
        return false;
    s_reporter_id = child;
    s_reporter.store(open_process(child), std::memory_order_release);
    return reporter_runs();
}

void sign_to_reporter() { sign(s_question); }

Sign wait_for_reporter(const u32 milliseconds)
{
    const int reporter = s_reporter.load(std::memory_order_acquire);
    return reporter < 0 ? Sign::ended : wait_for(s_answer, reporter, milliseconds);
}

void part_with_reporter(const u32 milliseconds)
{
    pollfd reporter{s_reporter.load(std::memory_order_acquire), POLLIN, 0};
    const u64 until = now_ms() + milliseconds;
    for (u64 now = now_ms(); now < until && poll(&reporter, 1, static_cast<int>(until - now)) < 0 && errno == EINTR;)
        now = now_ms();
    forget_reporter();
}

void put_failure(Question& question, Platform::Fault& fault)
{
    Failure& failure = failure_of(question);
    failure.info = fault.info;
    std::memcpy(&failure.registers, &fault.thread.registers.uc_mcontext.gregs, sizeof(failure.registers));
    static_assert(sizeof(failure.frames) == sizeof(fault.thread.frames));
    failure.count = fault.thread.count;
    std::memcpy(failure.frames, fault.thread.frames, sizeof(failure.frames));
}

// Only a thread itself can walk its stack here.
void put_threads(Question& question)
{
    ToldThreads& told = told_threads(s_block->threads);
    told.count = 0;
    const auto add = [&](const u32 id)
    {
        if (told.count == std::size(told.thread))
            return;
        ToldThread& thread = told.thread[told.count];
        thread = {};
        thread.id = id;
        const std::string folder = "/proc/self/task/" + std::to_string(id);
        std::string name;
        std::getline(std::ifstream(folder + "/comm"), name);
        copy_text(thread.name, name.c_str());
        // (What it waits for is asked before the look: the look wakes it.)
        thread.call = call_of(folder);
        thread.lock_owner = lock_owner_of(question.lock_waits, id);
        if (id == question.asker)
        {
            thread.call = ToldThread::RUNS;
            thread.count = backtrace(thread.frames, std::size(thread.frames));
        }
        else if (!Platform::look_at_thread(id, [](const Platform::ThreadState& state, u64, void* context) {
                     put_state(*static_cast<ToldThread*>(context), state);
                 }, &thread))
            thread.call = ToldThread::UNKNOWN;
        ++told.count;
    };

    add(question.thread);
    if (question.kind != Kind::Hang)
        return;
    std::error_code error;
    for (const std::filesystem::directory_entry& task : std::filesystem::directory_iterator("/proc/self/task", error))
        if (const auto id = static_cast<u32>(std::atoi(task.path().filename().c_str())); id != question.thread && id != question.asker)
            add(id);
}

bool count_work(Work& work)
{
    std::array<u64, 8> spent{}; // user, nice, system, idle, waiting for the disk, interrupts, soft ones, stolen
    std::ifstream system("/proc/stat");
    std::string word;
    system >> word;
    for (u64& time : spent)
        system >> time;

    std::ifstream self("/proc/self/stat");
    std::string line;
    std::getline(self, line);
    unsigned long user = 0, kernel = 0;
    const size_t name_end = line.rfind(')');
    if (!system || name_end == line.npos ||
        std::sscanf(line.c_str() + name_end + 1, " %*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &user, &kernel) != 2)
        return false;

    work = {};
    for (const u64 time : spent)
        work.system += time;
    work.idle = spent[3] + spent[4];
    work.game = user + kernel;
    std::ifstream traffic("/proc/self/io");
    for (u64 bytes; traffic >> word >> bytes;)
        if (word == "rchar:")
            work.read_bytes = bytes;
        else if (word == "wchar:")
            work.written_bytes = bytes;
    return true;
}

std::optional<Post> take_post()
{
    // The key and the numbers: the memory, the question, the answer, the game twice.
    std::vector<std::string> words;
    const std::string line = Platform::command_line();
    for (size_t at = 0; at < line.size(); at += words.back().size() + 1)
        words.emplace_back(line.c_str() + at);
    if (words.size() != 7 || words[1] != REPORTER_KEY)
        return {};
    const auto number = [&](const size_t index) { return std::atoi(words[index + 2].c_str()); };
    // A reporter that fails leaves nothing behind.
    const rlimit none{};
    setrlimit(RLIMIT_CORE, &none);
    for (int i = 0; i < 4; ++i)
        fcntl(number(i), F_SETFD, FD_CLOEXEC);

    void* const memory = mmap(nullptr, sizeof(Block), PROT_READ | PROT_WRITE, MAP_SHARED, number(0), 0);
    if (memory == MAP_FAILED)
        std::exit(EXIT_FAILURE);
    s_block = static_cast<Block*>(memory);
    s_question = number(1);
    s_answer = number(2);
    s_game = number(3);
    return Post{s_block, std::make_shared<const Game>(s_game, number(4), s_block->threads)};
}

Sign wait_for_game() { return wait_for(s_question, s_game, Platform::kForever); }
void sign_to_game() { sign(s_answer); }

// (Not by the priority: a process may lower its own, and may not raise it back.)
void give_way(const bool give)
{
    constexpr sched_param usual{};
    sched_setscheduler(0, give ? SCHED_BATCH : SCHED_OTHER, &usual);
}

std::optional<u32> fatal_end_of(const Game& game)
{
    // The account is there once the parent of the game has taken note of the end.
    for (const u64 until = now_ms() + 5000; now_ms() < until;)
    {
        ProcessEnd end{};
        end.mask = kAskEnd;
        if (!ioctl(game.process, kGetInfo, &end) && end.mask & kAskEnd)
        {
            const int by = WIFSIGNALED(end.code) ? WTERMSIG(end.code) : 0;
            for (const int failure : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT, SIGSYS})
                if (by == failure)
                    return static_cast<u32>(by);
            return {};
        }
        // A kernel that knows no such question answers so at once.
        if (errno == ENOTTY || errno == EINVAL)
            return {};
        Platform::sleep_finely(std::chrono::milliseconds(20));
    }
    return {};
}
} // namespace Report
