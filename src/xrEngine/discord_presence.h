// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Platform/LocalPipe.h"
#include "xrCore/Platform/Thread.h"
#include "xrCore/Threading/OwnThread.h"

// Shows the game in the player's Discord profile. The Discord client on this computer is asked over its local pipe
// (its documented RPC protocol: "SET_ACTIVITY"); nothing else is sent, and without a running client nothing happens
// until one starts.
class DiscordPresence
{
    Threading::OwnThread m_thread;
    Platform::Signal m_stop;
    Platform::LocalPipe m_client;

public:
    DiscordPresence() = default;
    ~DiscordPresence() { stop(); }

    DiscordPresence(const DiscordPresence&) = delete;
    DiscordPresence& operator=(const DiscordPresence&) = delete;

    void start();
    void stop();
};
