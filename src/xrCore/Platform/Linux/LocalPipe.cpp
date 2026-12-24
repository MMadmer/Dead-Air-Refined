// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/LocalPipe.h"

#include "xrCore/Platform/System.h"

#include <cerrno>
#include <cstring>
#include <string>
#include <utility>

#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace Platform
{
struct LocalPipe::State
{
    int socket{-1};
    const int over{eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)};

    void close()
    {
        if (socket >= 0)
            ::close(std::exchange(socket, -1));
    }

    template <typename Operation>
    bool transfer(const u32 size, const short awaited, Operation&& operation)
    {
        for (u32 done = 0; done < size;)
        {
            pollfd ready[] = {{socket, awaited, 0}, {over, POLLIN, 0}};
            if (poll(ready, 2, -1) < 0)
            {
                if (errno == EINTR)
                    continue;
                return false;
            }
            if (ready[1].revents)
                return false;
            const ssize_t count = operation(done);
            if (count > 0)
                done += static_cast<u32>(count);
            else if (!count || (errno != EINTR && errno != EAGAIN))
                return false;
        }
        return true;
    }
};

LocalPipe::LocalPipe() : m_state(std::make_unique<State>()) {}

LocalPipe::~LocalPipe()
{
    m_state->close();
    if (m_state->over >= 0)
        ::close(m_state->over);
}

bool LocalPipe::connect(const pcstr name)
{
    m_state->close();
    if (m_state->over < 0)
        return false;
    pollfd ended{m_state->over, POLLIN, 0};
    if (poll(&ended, 1, 0) != 0)
        return false;

    std::string folder;
    for (const pcstr place : {"XDG_RUNTIME_DIR", "TMPDIR"})
        if (folder.empty())
            folder = variable(place);
    const std::string path = (folder.empty() ? "/tmp" : folder) + '/' + name;
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof(address.sun_path))
        return false;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);

    m_state->socket = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (m_state->socket >= 0 && ::connect(m_state->socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0)
        return true;
    m_state->close();
    return false;
}

bool LocalPipe::read(void* data, const u32 size)
{
    return m_state->transfer(size, POLLIN,
        [&](const u32 done) { return recv(m_state->socket, static_cast<u8*>(data) + done, size - done, MSG_DONTWAIT); });
}

bool LocalPipe::write(const void* data, const u32 size)
{
    return m_state->transfer(size, POLLOUT, [&](const u32 done) {
        return send(m_state->socket, static_cast<const u8*>(data) + done, size - done, MSG_DONTWAIT | MSG_NOSIGNAL);
    });
}

void LocalPipe::end()
{
    const u64 one = 1;
    [[maybe_unused]] const ssize_t told = ::write(m_state->over, &one, sizeof(one));
}
} // namespace Platform
