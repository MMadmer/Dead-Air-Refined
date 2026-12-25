// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "Windows.h"

#include <sys/resource.h>
#include <unistd.h>

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cwchar>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

// A handle of a thread is waited for once, to its end; an event lets one thread through and is reset by that.
struct Win32Object
{
    std::mutex mutex;
    std::condition_variable changed;
    bool set = false;
    std::thread thread;
    std::atomic<pid_t> id{0};
};

BOOL QueryPerformanceCounter(LARGE_INTEGER* const counter)
{
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    counter->QuadPart = int64_t(now.tv_sec) * 1'000'000'000 + now.tv_nsec;
    return TRUE;
}

BOOL QueryPerformanceFrequency(LARGE_INTEGER* const frequency)
{
    frequency->QuadPart = 1'000'000'000;
    return TRUE;
}

void InitializeCriticalSection(CRITICAL_SECTION* const section)
{
    pthread_mutexattr_t attributes;
    pthread_mutexattr_init(&attributes);
    pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(section, &attributes);
    pthread_mutexattr_destroy(&attributes);
}

void DeleteCriticalSection(CRITICAL_SECTION* const section) { pthread_mutex_destroy(section); }
void EnterCriticalSection(CRITICAL_SECTION* const section) { pthread_mutex_lock(section); }
void LeaveCriticalSection(CRITICAL_SECTION* const section) { pthread_mutex_unlock(section); }

HANDLE CreateThread(void*, size_t, DWORD (*const entry)(LPVOID), const LPVOID parameter, DWORD, DWORD*)
try
{
    auto object = std::make_unique<Win32Object>();
    object->thread = std::thread([entry, parameter, own = object.get()] {
        own->id = gettid();
        own->id.notify_all();
        entry(parameter);
    });
    object->id.wait(0);
    return object.release();
}
catch (const std::system_error&)
{
    return nullptr;
}

// A level above the usual one is given to those the system allows it, and to nobody else.
BOOL SetThreadPriority(const HANDLE thread, const int priority)
{
    return setpriority(PRIO_PROCESS, id_t(thread->id.load()), -5 * priority) == 0;
}

void SetThreadDescription(const HANDLE thread, const wchar_t* const name)
{
    char text[16]{}; // the system keeps no more
    for (size_t at = 0; at + 1 < sizeof(text) && name[at]; ++at)
        text[at] = char(name[at]);
    pthread_setname_np(thread->thread.native_handle(), text);
}

HANDLE CreateEvent(void*, BOOL, const BOOL set, const wchar_t*)
{
    auto* const object = new Win32Object;
    object->set = set;
    return object;
}

BOOL SetEvent(const HANDLE event)
{
    {
        const std::lock_guard lock(event->mutex);
        event->set = true;
    }
    event->changed.notify_one();
    return TRUE;
}

DWORD WaitForSingleObject(const HANDLE object, DWORD)
{
    if (object->thread.joinable())
    {
        object->thread.join();
        return 0;
    }
    std::unique_lock lock(object->mutex);
    object->changed.wait(lock, [object] { return object->set; });
    object->set = false;
    return 0;
}

BOOL CloseHandle(const HANDLE object)
{
    if (object->thread.joinable())
        object->thread.detach();
    delete object;
    return TRUE;
}

void OutputDebugStringA(const char* const text) { std::fputs(text, stderr); }

void OutputDebugStringW(const wchar_t* const text) { std::fprintf(stderr, "%ls", text); }
