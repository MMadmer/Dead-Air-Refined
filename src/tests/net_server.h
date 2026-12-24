// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A server without a network, under the tests of whoever asks one: an asset, and what becomes of every request for it.
#pragma once

#include "check.h"

#include "xrNet/Client.h"

#include <algorithm>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace tests
{
// What a server does with one request.
struct Turn
{
    unsigned status{206};
    std::uint64_t breaks{~std::uint64_t{}}; // the connection drops after this many bytes of the body
    std::string url;                        // where the request was redirected to
    std::string length;                     // what the answer says of its length
};

struct Server
{
    std::string asset;
    std::deque<Turn> turns; // the last one stays
    std::vector<Net::Request> requests;
};

class ServerResponse final : public Net::Response
{
public:
    ServerResponse(std::string body, std::uint64_t breaks) : m_body(std::move(body)), m_breaks(breaks) {}

    Net::Failure Read(std::span<const std::uint8_t>& piece) override
    {
        piece = {};
        if (m_at == m_breaks)
            return Net::Failure::Transfer;
        const std::size_t size = static_cast<std::size_t>(std::min<std::uint64_t>({7, m_body.size() - m_at, m_breaks - m_at}));
        piece = {reinterpret_cast<const std::uint8_t*>(m_body.data()) + m_at, size};
        m_at += size;
        return Net::Failure::None;
    }

private:
    std::string m_body;
    std::uint64_t m_breaks;
    std::size_t m_at{};
};

class ServerTransport final : public Net::Transport
{
public:
    explicit ServerTransport(Server& server) : m_server(server) {}

    std::unique_ptr<Net::Response> Send(
        const Net::Url&, Net::Request request, std::stop_token cancel, Net::Failure& failure) override
    {
        const Turn turn = m_server.turns.front();
        if (m_server.turns.size() > 1)
            m_server.turns.pop_front();
        std::size_t begin = 0;
        std::size_t end = m_server.asset.size();
        if (turn.status == 206 && !request.headers.empty())
        {
            const std::string& range = request.headers.front().value; // bytes=<begin>-<last>
            const std::size_t dash = range.find('-');
            begin = std::stoull(range.substr(6));
            end = std::min<std::size_t>(end, std::stoull(range.substr(dash + 1)) + 1);
        }
        const std::string url = turn.url.empty() ? request.url : turn.url;
        if (request.method == "HEAD")
            end = begin;
        m_server.requests.push_back(std::move(request));
        failure = cancel.stop_requested() ? Net::Failure::Cancelled : turn.status ? Net::Failure::None : Net::Failure::Connect;
        if (failure != Net::Failure::None)
            return {};
        const bool found = turn.status < 300;
        auto response = std::make_unique<ServerResponse>(found ? m_server.asset.substr(begin, end - begin) : "no", turn.breaks);
        response->status = turn.status;
        response->url = url;
        if (!turn.length.empty())
            response->headers.push_back({"content-length", turn.length});
        if (turn.status == 206)
            response->headers.push_back({"content-range", "bytes " + std::to_string(begin) + "-" + std::to_string(end - 1) + "/" +
                std::to_string(m_server.asset.size())});
        return response;
    }

private:
    Server& m_server;
};

inline Net::Client client_of(Server& server, Net::ClientOptions options = {})
{
    options.pause = {};
    return Net::Client(std::move(options), std::make_unique<ServerTransport>(server));
}
} // namespace tests
