// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "discord_presence.h"

#include "xrCore/Platform/System.h"
#include "xrCore/Threading/ThreadUtil.h"

namespace
{
// The application "Dead Air Refined": its name and its pictures (misc/media/discord) are set in Discord's developer portal.
constexpr pcstr DISCORD_APP_ID = "1583862808951529625";
constexpr u32 RETRY_INTERVAL_MS = 15000;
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

bool send(Platform::LocalPipe& pipe, Opcode opcode, std::string_view text)
{
    xr_vector<u8> frame(sizeof(FrameHeader) + text.size());
    const FrameHeader header{ opcode, static_cast<u32>(text.size()) };
    std::memcpy(frame.data(), &header, sizeof(header));
    std::memcpy(frame.data() + sizeof(header), text.data(), text.size());
    return pipe.write(frame.data(), static_cast<u32>(frame.size()));
}

bool receive(Platform::LocalPipe& pipe, Opcode& opcode, xr_string& text)
{
    FrameHeader header;
    if (!pipe.read(&header, sizeof(header)) || header.size > MAX_FRAME_SIZE)
        return false;
    opcode = header.opcode;
    text.resize(header.size);
    return !header.size || pipe.read(text.data(), header.size);
}

// Every running client takes the first free number; the one of Flatpak (Linux) has a folder of its own.
bool find_client(Platform::LocalPipe& pipe)
{
    for (int i = 0; i < 10; ++i)
    {
        for (const pcstr place : { "", "app/com.discordapp.Discord/" })
        {
            string64 name;
            xr_sprintf(name, "%sdiscord-ipc-%d", place, i);
            if (pipe.connect(name))
                return true;
        }
    }
    return false;
}

// Returns when the client has gone or the game stops.
void show_activity(Platform::LocalPipe& pipe)
{
    if (!find_client(pipe))
        return;

    string256 message;
    xr_sprintf(message, R"({"v":1,"client_id":"%s"})", DISCORD_APP_ID);
    if (!send(pipe, Opcode::Handshake, message))
        return;

    xr_sprintf(message,
        R"({"cmd":"SET_ACTIVITY","args":{"pid":%u,"activity":{"type":0,"state":"Grizzly Engine","assets":{"large_image":"logo"}}},"nonce":"1"})",
        Platform::process_id());

    Opcode opcode;
    xr_string text;
    bool shown = false;
    while (receive(pipe, opcode, text))
    {
        switch (opcode)
        {
        case Opcode::Frame:
            // The first frame says that the handshake is accepted.
            if (!shown && !send(pipe, Opcode::Frame, message))
                return;
            shown = true;
            break;
        case Opcode::Ping:
            if (!send(pipe, Opcode::Pong, text))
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
    if (m_thread.joinable())
        return;
    m_thread = Threading::RunThread("Discord presence", [this]
    {
        do
        {
            show_activity(m_client);
        } while (!m_stop.wait(RETRY_INTERVAL_MS));
    });
}

void DiscordPresence::stop()
{
    if (!m_thread.joinable())
        return;
    m_stop.raise();
    m_client.end();
    m_thread.join();
}
