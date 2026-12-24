// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/LocalPipe.h"

#include "Headers.h"

#include <string>

namespace Platform
{
struct LocalPipe::State
{
    HANDLE pipe{INVALID_HANDLE_VALUE};
    const HANDLE ready{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    const HANDLE over{CreateEventW(nullptr, TRUE, FALSE, nullptr)};

    void close()
    {
        if (pipe != INVALID_HANDLE_VALUE)
            CloseHandle(std::exchange(pipe, INVALID_HANDLE_VALUE));
    }

    template <typename Operation>
    bool transfer(const u32 size, Operation&& operation)
    {
        for (u32 done = 0; done < size;)
        {
            OVERLAPPED overlapped{};
            overlapped.hEvent = ready;
            if (!operation(done, overlapped) && GetLastError() != ERROR_IO_PENDING)
                return false;

            const HANDLE events[] = {ready, over};
            const bool ended = WaitForMultipleObjects(2, events, FALSE, INFINITE) != WAIT_OBJECT_0;
            if (ended)
                CancelIoEx(pipe, &overlapped);

            DWORD count = 0;
            if (!GetOverlappedResult(pipe, &overlapped, &count, TRUE) || !count || ended)
                return false;
            done += count;
        }
        return true;
    }
};

LocalPipe::LocalPipe() : m_state(std::make_unique<State>()) {}

LocalPipe::~LocalPipe()
{
    m_state->close();
    for (const HANDLE event : {m_state->ready, m_state->over})
        if (event)
            CloseHandle(event);
}

bool LocalPipe::connect(const pcstr name)
{
    m_state->close();
    if (!m_state->ready || !m_state->over || WaitForSingleObject(m_state->over, 0) == WAIT_OBJECT_0)
        return false;
    // The other side may not act on the player's behalf.
    m_state->pipe = CreateFileA((std::string("\\\\.\\pipe\\") + name).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
    return m_state->pipe != INVALID_HANDLE_VALUE;
}

bool LocalPipe::read(void* data, const u32 size)
{
    return m_state->transfer(size, [&](const u32 done, OVERLAPPED& overlapped) {
        return ReadFile(m_state->pipe, static_cast<u8*>(data) + done, size - done, nullptr, &overlapped);
    });
}

bool LocalPipe::write(const void* data, const u32 size)
{
    return m_state->transfer(size, [&](const u32 done, OVERLAPPED& overlapped) {
        return WriteFile(m_state->pipe, static_cast<const u8*>(data) + done, size - done, nullptr, &overlapped);
    });
}

void LocalPipe::end()
{
    if (m_state->over)
        SetEvent(m_state->over);
}
} // namespace Platform
