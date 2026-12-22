// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "discord_presence.h"

#include "xrCore/Threading/ThreadUtil.h"

#ifdef XR_PLATFORM_WINDOWS
namespace
{
// The application "Dead Air Refined": its name and its pictures (misc/media/discord) are set in Discord's developer portal.
constexpr pcstr DISCORD_APP_ID = "1583862808951529625";
constexpr DWORD RETRY_INTERVAL_MS = 15000;
constexpr u32 MAX_FRAME_SIZE = 64 * 1024;

enum class Opcode : u32
{
    Handshake = 0,
    Frame = 1,
    Close = 2,
    Ping = 3,
    Pong = 4,
};

struct FrameHeader
{
    Opcode opcode;
    u32 size;
};

// One connection to the Discord client: whole frames in and out, given up as soon as the stop event is set.
class DiscordPipe
{
    HANDLE m_pipe{ INVALID_HANDLE_VALUE };
    HANDLE m_ready{};
    HANDLE m_stop{};

    template <typename Operation>
    bool transfer(u32 size, Operation&& operation)
    {
        for (u32 done = 0; done < size;)
        {
            OVERLAPPED overlapped{};
            overlapped.hEvent = m_ready;
            if (!operation(done, overlapped) && GetLastError() != ERROR_IO_PENDING)
                return false;

            const HANDLE events[] = { m_ready, m_stop };
            const bool stopped = WaitForMultipleObjects(2, events, FALSE, INFINITE) != WAIT_OBJECT_0;
            if (stopped)
                CancelIoEx(m_pipe, &overlapped);

            DWORD count = 0;
            if (!GetOverlappedResult(m_pipe, &overlapped, &count, TRUE) || !count || stopped)
                return false;
            done += count;
        }
        return true;
    }

    bool read(void* data, u32 size)
    {
        return transfer(size, [&](u32 done, OVERLAPPED& overlapped)
        {
            return ReadFile(m_pipe, static_cast<u8*>(data) + done, size - done, nullptr, &overlapped);
        });
    }

    bool write(const void* data, u32 size)
    {
        return transfer(size, [&](u32 done, OVERLAPPED& overlapped)
        {
            return WriteFile(m_pipe, static_cast<const u8*>(data) + done, size - done, nullptr, &overlapped);
        });
    }

public:
    explicit DiscordPipe(HANDLE stop) : m_ready(CreateEventA(nullptr, TRUE, FALSE, nullptr)), m_stop(stop)
    {
        // Every running Discord client takes the first free number. The client may not act on the player's behalf.
        for (int i = 0; m_ready && i < 10 && m_pipe == INVALID_HANDLE_VALUE; ++i)
        {
            string64 name;
            xr_sprintf(name, "\\\\.\\pipe\\discord-ipc-%d", i);
            m_pipe = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        }
    }

    ~DiscordPipe()
    {
        if (m_pipe != INVALID_HANDLE_VALUE)
            CloseHandle(m_pipe);
        if (m_ready)
            CloseHandle(m_ready);
    }

    DiscordPipe(const DiscordPipe&) = delete;
    DiscordPipe& operator=(const DiscordPipe&) = delete;

    explicit operator bool() const { return m_pipe != INVALID_HANDLE_VALUE; }

    bool send(Opcode opcode, std::string_view text)
    {
        xr_vector<u8> frame(sizeof(FrameHeader) + text.size());
        const FrameHeader header{ opcode, static_cast<u32>(text.size()) };
        std::memcpy(frame.data(), &header, sizeof(header));
        std::memcpy(frame.data() + sizeof(header), text.data(), text.size());
        return write(frame.data(), static_cast<u32>(frame.size()));
    }

    bool receive(Opcode& opcode, xr_string& text)
    {
        FrameHeader header;
        if (!read(&header, sizeof(header)) || header.size > MAX_FRAME_SIZE)
            return false;
        opcode = header.opcode;
        text.resize(header.size);
        return !header.size || read(text.data(), header.size);
    }
};

// Returns when the client has gone or the game stops.
void show_activity(HANDLE stop)
{
    DiscordPipe pipe(stop);
    if (!pipe)
        return;

    string256 message;
    xr_sprintf(message, R"({"v":1,"client_id":"%s"})", DISCORD_APP_ID);
    if (!pipe.send(Opcode::Handshake, message))
        return;

    xr_sprintf(message,
        R"({"cmd":"SET_ACTIVITY","args":{"pid":%u,"activity":{"type":0,"state":"Grizzly Engine","assets":{"large_image":"logo"}}},"nonce":"1"})",
        GetCurrentProcessId());

    Opcode opcode;
    xr_string text;
    bool shown = false;
    while (pipe.receive(opcode, text))
    {
        switch (opcode)
        {
        case Opcode::Frame:
            // The first frame says that the handshake is accepted.
            if (!shown && !pipe.send(Opcode::Frame, message))
                return;
            shown = true;
            break;
        case Opcode::Ping:
            if (!pipe.send(Opcode::Pong, text))
                return;
            break;
        case Opcode::Close: return;
        default: break;
        }
    }
}
} // namespace

void DiscordPresence::start()
{
    if (m_stop)
        return;

    m_stop = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    if (!m_stop)
        return;

    m_thread = Threading::RunThread("Discord presence", [stop = m_stop]
    {
        do
        {
            show_activity(stop);
        } while (WaitForSingleObject(stop, RETRY_INTERVAL_MS) == WAIT_TIMEOUT);
    });
}

void DiscordPresence::stop()
{
    if (!m_stop)
        return;

    SetEvent(m_stop);
    m_thread.join();
    CloseHandle(m_stop);
    m_stop = nullptr;
}
#else
void DiscordPresence::start() {}
void DiscordPresence::stop() {}
#endif
