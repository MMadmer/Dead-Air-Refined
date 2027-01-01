// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Client.h"
#include "Text.h"

#include <algorithm>
#include <condition_variable>
#include <mutex>

namespace
{
// `Content-Range: bytes <start>-<end>/<total>`. A server that answers from another offset, or about a resource of another length,
// answers about another file.
bool content_range(std::string_view value, std::uint64_t& start, std::uint64_t& total)
{
    if (!value.starts_with("bytes "))
        return false;
    value.remove_prefix(6);
    const std::size_t dash = value.find('-');
    const std::size_t slash = value.find('/');
    return dash < slash && slash != std::string_view::npos && Net::ReadNumber(value.substr(0, dash), start) &&
        Net::ReadNumber(value.substr(slash + 1), total);
}

// A header is one line: whatever a value was made of, it adds no other.
bool one_line(std::string_view text) { return text.find_first_of(std::string_view("\r\n\0", 3)) == std::string_view::npos; }

// The answer to a HEAD says the length of a body it does not carry.
bool carries_body(const Net::Request& request) { return request.method != "HEAD"; }

// `carried`: the length the answer names is of the body that follows.
Net::Failure read_whole(
    Net::Response& response, bool carried, std::size_t limit, std::string& body, const std::function<void()>& heard = {})
{
    body.clear();
    if (heard)
        heard();
    if (carried && response.ContentLength() > limit)
        return Net::Failure::TooLarge;
    while (true)
    {
        std::span<const std::uint8_t> piece;
        Net::Failure failure = response.Read(piece);
        if (failure == Net::Failure::None && piece.empty())
            return failure;
        if (failure == Net::Failure::None && piece.size() > limit - body.size())
            failure = Net::Failure::TooLarge;
        if (failure != Net::Failure::None)
        {
            body.clear();
            return failure;
        }
        body.append(reinterpret_cast<const char*>(piece.data()), piece.size());
        if (heard)
            heard();
    }
}
} // namespace

const char* Net::Describe(Failure failure)
{
    switch (failure)
    {
    case Failure::None: return "";
    case Failure::Unavailable: return "the HTTP client could not start";
    case Failure::Address: return "the address cannot be asked";
    case Failure::Name: return "the name of the server was not found";
    case Failure::Connect: return "could not connect";
    case Failure::Secure: return "the secure connection broke off";
    case Failure::Certificate: return "the certificate of the server is not trusted";
    case Failure::Silence: return "nothing came in time";
    case Failure::Request: return "the request failed";
    case Failure::Transfer: return "the transfer was interrupted";
    case Failure::TooLarge: return "the answer is larger than allowed";
    case Failure::Cancelled: return "cancelled";
    }
    return "";
}

std::string_view Net::Response::Header(std::string_view name) const
{
    for (const Net::Header& header : headers)
        if (Net::SameWord(header.name, name))
            return header.value;
    return {};
}

std::uint64_t Net::Response::ContentLength() const
{
    std::uint64_t length = 0;
    return Net::ReadNumber(Header("Content-Length"), length) ? length : 0;
}

Net::Client::Client(ClientOptions options) : Client(std::move(options), nullptr) {}

Net::Client::Client(ClientOptions options, std::unique_ptr<Transport> transport)
    : m_options(std::move(options)), m_transport(std::move(transport))
{
    m_options.redirects = m_options.redirects && !m_options.allow;
}

std::unique_ptr<Net::Response> Net::Client::Send(Request request, const std::stop_token& cancel, Failure& failure)
{
    failure = Failure::Address;
    Url url;
    if (!ParseUrl(request.url, url) || url.user || (m_options.allow && !m_options.allow(url)) || !one_line(request.method))
        return {};
    for (const Net::Header& header : request.headers)
    {
        failure = Failure::Request;
        if (header.name.empty() || !one_line(header.name) || !one_line(header.value))
            return {};
    }
    if (!m_transport)
        m_transport = OpenTransport(m_options);
    if (!m_transport)
    {
        failure = Failure::Unavailable;
        return {};
    }
    failure = Failure::None;
    return m_transport->Send(url, std::move(request), cancel, failure);
}

bool Net::Client::Pause(unsigned failures, const std::stop_token& cancel) const
{
    std::mutex lock;
    std::condition_variable_any never;
    std::unique_lock guard(lock);
    never.wait_for(guard, cancel, m_options.pause * (1u << std::min(failures - 1, 5u)), [] { return false; });
    return !cancel.stop_requested();
}

Net::Failure Net::Exchange(Client& client, Request request, std::size_t limit, Answer& answer, const std::stop_token& cancel,
    const std::function<void()>& heard)
{
    Failure failure{};
    const bool carried = carries_body(request);
    const std::unique_ptr<Response> response = client.Send(std::move(request), cancel, failure);
    if (!response)
        return failure;
    failure = read_whole(*response, carried, limit, answer.body, heard);
    answer.status = response->status;
    answer.headers = std::move(response->headers);
    return failure;
}

Net::Fetch Net::FetchText(Client& client, Request request, std::size_t limit, std::string& body, std::string& error,
    const std::stop_token& cancel)
{
    body.clear();
    Failure failure{};
    const bool carried = carries_body(request);
    const std::unique_ptr<Response> response = client.Send(std::move(request), cancel, failure);
    if (response && response->status == 404)
        return Fetch::NotFound;
    if (response && response->status != 200)
    {
        error = "HTTP " + std::to_string(response->status);
        return Fetch::Refused;
    }
    if (response)
        failure = read_whole(*response, carried, limit, body);
    error = Describe(failure);
    return failure == Failure::None ? Fetch::Ok : failure == Failure::TooLarge ? Fetch::Refused : Fetch::Failed;
}

Net::Outcome Net::FetchRange(Client& client, Asset& asset, std::uint64_t begin, std::uint64_t end,
    const std::function<bool(const std::uint8_t* data, std::size_t size)>& sink, const std::stop_token& cancel, std::string& error)
{
    const bool fromStart = !begin;
    if (asset.size)
        end = std::min(end, asset.size);
    unsigned failures = 0;
    bool refused = false; // the last attempt was answered, and not with the asset
    while (begin < end)
    {
        if (failures == MaximumAttempts)
            return refused ? Outcome::Refused : Outcome::Failed;
        if (cancel.stop_requested() || (failures && !client.Pause(failures, cancel)))
        {
            error = Describe(Failure::Cancelled);
            return Outcome::Cancelled;
        }

        const bool viaDirect = !asset.direct.empty();
        Failure failure{};
        const std::unique_ptr<Response> response = client.Send({.url = viaDirect ? asset.direct : asset.url,
            .headers = {{"Range", "bytes=" + std::to_string(begin) + "-" + std::to_string(end - 1)}}}, cancel, failure);
        if (!response)
        {
            error = Describe(failure);
            asset.direct.clear();
            refused = false;
            ++failures;
            continue;
        }
        std::uint64_t start = 0;
        std::uint64_t total = 0;
        const std::uint64_t length = response->ContentLength();
        const bool partial = response->status == 206 && content_range(response->Header("Content-Range"), start, total);
        if (!asset.size && (asset.size = partial ? total : response->status == 200 ? length : 0) != 0)
            end = std::min(end, asset.size);
        const bool whole = fromStart && end == asset.size;
        // A server without ranges sends the whole asset every time: what was taken of it is passed over.
        std::uint64_t passed = 0;
        if (whole && response->status == 200 && (!length || length == asset.size))
            passed = begin;
        else if (!partial || start != begin || total != asset.size)
        {
            error = "the download returned HTTP " + std::to_string(response->status);
            if (viaDirect)
            {
                asset.direct.clear();
                continue;
            }
            if (response->status == 200)
                return Outcome::NoRanges;
            if (response->status == 404)
                return Outcome::NotFound;
            refused = true;
            ++failures;
            continue;
        }
        if (!viaDirect)
            asset.direct = response->url;

        while (begin < end)
        {
            std::span<const std::uint8_t> piece;
            failure = response->Read(piece);
            if (failure == Failure::Cancelled)
                break;
            if (failure != Failure::None || piece.empty())
            {
                error = Describe(Failure::Transfer);
                refused = false;
                ++failures;
                break;
            }
            const std::uint64_t over = std::min<std::uint64_t>(piece.size(), passed);
            passed -= over;
            piece = piece.subspan(static_cast<std::size_t>(over));
            piece = piece.first(static_cast<std::size_t>(std::min<std::uint64_t>(piece.size(), end - begin)));
            if (piece.empty())
                continue;
            if (!sink(piece.data(), piece.size()))
                return Outcome::Rejected;
            begin += piece.size();
            failures = 0;
        }
    }
    // What an attempt before failed with no longer describes anything.
    error.clear();
    return Outcome::Done;
}
