// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Common/Noncopyable.hpp"
#include "xrCore/xr_types.h"

#include <memory>

namespace Platform
{
// A talk with another program of this computer under the name it listens on: a pipe of Windows, a socket in the user's
// runtime folder on Linux. One thread talks.
class LocalPipe final : Noncopyable
{
public:
    LocalPipe();
    ~LocalPipe();

    // The talk before, if any, is over. False: nobody listens under the name.
    [[nodiscard]] bool connect(pcstr name);

    // All of it, or false: the other side has gone, or the talk was ended.
    [[nodiscard]] bool read(void* data, u32 size);
    [[nodiscard]] bool write(const void* data, u32 size);

    // From any thread: whoever waits above comes back, and nothing goes through any more, by a later connection either.
    void end();

private:
    struct State;
    std::unique_ptr<State> m_state;
};
} // namespace Platform
