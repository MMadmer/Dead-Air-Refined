// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The one HTTP client: a request, a small text, an answer whatever its status, and a range of an asset that arrives whatever the
// connection does.

#include "Transport.h"
#include "Url.h"

#include <functional>

namespace Net
{
struct ClientOptions : SessionOptions
{
    // Judges every address a request is to be sent to. A client with a rule follows no redirects: they are not asked about.
    std::function<bool(const Url& url)> allow;
    // The pause after the first attempt that brought nothing; it doubles with every other one, up to 32 times.
    std::chrono::milliseconds pause{1000};
};

// One per thread. The connections of a client are used again, so the dozens of requests made to one host shake hands once.
class Client
{
public:
    explicit Client(ClientOptions options);
    // Over a transport of the caller's.
    Client(ClientOptions options, std::unique_ptr<Transport> transport);

    std::unique_ptr<Response> Send(Request request, const std::stop_token& cancel, Failure& failure);

    // The pause after `failures` attempts in a row. False when it was cut short.
    bool Pause(unsigned failures, const std::stop_token& cancel) const;

private:
    ClientOptions m_options;
    std::unique_ptr<Transport> m_transport;
};

struct Answer
{
    unsigned status{};
    Headers headers;
    std::string body;
};

// A request with its whole answer, whatever the status: a service explains a refusal in the body. An answer that weighs more than
// `limit` is given up, and none of it is kept. `heard` is called with every sign of life from the server.
Failure Exchange(Client& client, Request request, std::size_t limit, Answer& answer, const std::stop_token& cancel = {},
    const std::function<void()>& heard = {});

enum class Fetch : std::uint8_t
{
    Ok,
    NotFound,
    Refused, // the server answers, and not with this text
    Failed   // the connection brings nothing
};

// A small text, whole. `error` says why there is none.
Fetch FetchText(Client& client, Request request, std::size_t limit, std::string& body, std::string& error,
    const std::stop_token& cancel = {});

// An asset read by range. The address its release download redirects to answers the requests after the first one directly; it is
// signed and expires, so a refusal from it sends the next request the long way round again.
struct Asset
{
    std::string url;
    std::uint64_t size{}; // zero when it is not known: the first answer says it
    std::string direct{};
};

enum class Outcome : std::uint8_t
{
    Done,
    NoRanges, // the server knows only whole assets, and a part was asked for
    NotFound,
    Rejected, // `sink` refused the bytes
    Refused,  // the server answers, and not with this asset
    Failed,   // the connection brings nothing
    Cancelled
};

// Attempts in a row that bring nothing before a transfer is given up.
inline constexpr unsigned MaximumAttempts = 5;

// Feeds [begin, end) of the asset to `sink`, in order, and no further than the asset goes. A dropped connection is taken up at the
// byte it stopped at, and only attempts that bring nothing count as failures.
Outcome FetchRange(Client& client, Asset& asset, std::uint64_t begin, std::uint64_t end,
    const std::function<bool(const std::uint8_t* data, std::size_t size)>& sink, const std::stop_token& cancel, std::string& error);
} // namespace Net
