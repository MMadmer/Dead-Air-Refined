// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Reading published assets over HTTP: one request, and a range of an asset that arrives whatever
// the connection does.

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace HttpClient
{
// One per thread. Connections are pooled per session, so the dozens of ranged requests made against
// one host reuse a connection instead of shaking hands for each.
class Session
{
public:
    Session() = default;
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    void* Handle(std::string& error);

private:
    void* m_session{};
};

// A single GET. `end` of zero asks for everything from `begin`; with both zero no range is asked for.
class Request
{
public:
    Request() = default;
    ~Request();
    Request(const Request&) = delete;
    Request& operator=(const Request&) = delete;

    bool Send(Session& session, const std::wstring& url, std::uint64_t begin, std::uint64_t end, std::string& error);

    unsigned Status() const { return m_status; }
    // Zero when the server does not say.
    std::uint64_t ContentLength() const;
    // Both ends are for the caller to check: a server that answers from another offset, or for a
    // resource of another length, answers about another file.
    bool ContentRange(std::uint64_t& start, std::uint64_t& total) const;
    // Where the redirects ended.
    std::wstring FinalUrl() const;

    bool Read(void* buffer, std::uint32_t capacity, std::uint32_t& read);

private:
    std::wstring Header(unsigned query) const;

    void* m_connection{};
    void* m_request{};
    unsigned m_status{};
};

// An asset read by range. The address its release download redirects to answers the requests after
// the first one directly; it is signed and expires, so a refusal from it sends the next request
// the long way round again.
struct Asset
{
    std::wstring url;
    std::uint64_t size{}; // zero when it is not known: the first answer says it
    std::wstring direct;
};

enum class Outcome
{
    Done,
    NoRanges, // the server knows only whole assets, and a part was asked for
    NotFound,
    Rejected, // `sink` refused the bytes
    Failed,
    Cancelled
};

// Attempts in a row that bring nothing before a transfer is given up.
inline constexpr unsigned MaximumAttempts = 5;

// Feeds [begin, end) of the asset to `sink`, in order, and no further than the asset goes. A dropped connection is taken up at the byte
// it stopped at, and only attempts that bring nothing count as failures.
Outcome FetchRange(Session& session, Asset& asset, std::uint64_t begin, std::uint64_t end,
    const std::function<bool(const std::uint8_t* data, std::size_t size)>& sink, const std::atomic_bool& cancel,
    std::string& error);

// The pause before attempt `failures` (from 1): 1, 2, 4, 8 s. False when cancelled meanwhile.
bool PauseBeforeRetry(unsigned failures, const std::atomic_bool& cancel);

std::wstring Widen(const std::string& utf8);
std::string Narrow(const std::wstring& value);
} // namespace HttpClient
