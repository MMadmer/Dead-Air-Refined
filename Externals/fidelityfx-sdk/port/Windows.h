// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the sources take of Windows - the threads, the events and the clock of the frame interpolation swap chain, the
// debug output - over POSIX (win32.cpp).
#pragma once

#include <vulkan/vulkan.h>

#include <pthread.h>

#include <cstdint>

#define WINAPI

using DWORD = uint32_t;
using BOOL = int;
using UINT64 = uint64_t;
using LPVOID = void*;

constexpr BOOL FALSE = 0;
constexpr BOOL TRUE = 1;
constexpr DWORD INFINITE = 0xffffffff;
constexpr int THREAD_PRIORITY_HIGHEST = 2;

#define TEXT(text) L##text

union LARGE_INTEGER
{
    int64_t QuadPart;
};

// Counts nanoseconds.
BOOL QueryPerformanceCounter(LARGE_INTEGER* counter);
BOOL QueryPerformanceFrequency(LARGE_INTEGER* frequency);

using CRITICAL_SECTION = pthread_mutex_t; // as there, its thread may enter it again

void InitializeCriticalSection(CRITICAL_SECTION* section);
void DeleteCriticalSection(CRITICAL_SECTION* section);
void EnterCriticalSection(CRITICAL_SECTION* section);
void LeaveCriticalSection(CRITICAL_SECTION* section);

struct Win32Object; // a thread or an event
using HANDLE = Win32Object*;

HANDLE CreateThread(void* security, size_t stack, DWORD (*entry)(LPVOID), LPVOID parameter, DWORD flags, DWORD* id);
BOOL SetThreadPriority(HANDLE thread, int priority);
void SetThreadDescription(HANDLE thread, const wchar_t* name);
HANDLE CreateEvent(void* security, BOOL manualReset, BOOL set, const wchar_t* name);
BOOL SetEvent(HANDLE event);
DWORD WaitForSingleObject(HANDLE object, DWORD milliseconds); // INFINITE alone
BOOL CloseHandle(HANDLE object);

void OutputDebugStringA(const char* text);
void OutputDebugStringW(const wchar_t* text);

// Of vulkan_win32.h. The swap chain copies the chain of structures it is made with, and knows these two.
struct VkSurfaceFullScreenExclusiveInfoEXT
{
    VkStructureType sType;
    void* pNext;
    int fullScreenExclusive;
};

struct VkSurfaceFullScreenExclusiveWin32InfoEXT
{
    VkStructureType sType;
    const void* pNext;
    void* hmonitor;
};
