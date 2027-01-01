// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// One HTTP request at a time, as the system carries it: WinHTTP on Windows, libcurl elsewhere. What a request means - what is
// retried, what an answer may weigh - is Client's.

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace Net
{
struct Url;

struct Header
{
    std::string name;
    std::string value;
};
using Headers = std::vector<Header>;

// How long a step may stand still. The last one is silence on the line, not the length of a transfer.
struct Timeouts
{
    std::chrono::milliseconds resolve{};
    std::chrono::milliseconds connect{};
    std::chrono::milliseconds send{};
    std::chrono::milliseconds receive{};
};

struct SessionOptions
{
    std::string agent;
    Timeouts timeouts;
    // The server's redirects are followed, from https to https alone.
    bool redirects{true};
    // The user's own sign-in answers a proxy or a server of the local network that asks for one.
    bool credentials{true};
};

struct Request
{
    std::string url;
    std::string method{"GET"};
    Headers headers;
    std::string body;
    std::optional<Timeouts> timeouts; // of this request, in place of the session's
};

enum class Failure : std::uint8_t
{
    None,
    Unavailable, // the system's client did not start
    Address,     // not an address, or one the client's rule refuses
    Name,        // the server's name leads nowhere
    Connect,
    Secure,      // the handshake broke off
    Certificate, // the server's is not trusted, or not at the time this computer shows
    Silence,     // nothing came in time
    Request,     // sent, and never answered
    Transfer,    // the answer broke off
    TooLarge,
    Cancelled
};

// Lower case, without a full stop.
const char* Describe(Failure failure);

// An answer whose headers have arrived. Destroying it abandons the rest of the body.
class Response
{
public:
    virtual ~Response() = default;

    // The next piece of the body, there until the next call. An empty one is the end.
    virtual Failure Read(std::span<const std::uint8_t>& piece) = 0;

    // The value of a header, or empty; case does not matter in the name.
    std::string_view Header(std::string_view name) const;
    // Zero when the server does not say.
    std::uint64_t ContentLength() const;

    unsigned status{};
    Headers headers;
    std::string url; // where the redirects ended
};

// Used by one thread at a time; its connections are kept open between the requests. It sends no cookies.
class Transport
{
public:
    virtual ~Transport() = default;

    // Returns when the headers are there. A stop ends the wait at once, here and in the answer's Read.
    virtual std::unique_ptr<Response> Send(const Url& url, Request request, std::stop_token cancel, Failure& failure) = 0;
};

// The system's transport, or null when it did not start.
std::unique_ptr<Transport> OpenTransport(const SessionOptions& options);
} // namespace Net
