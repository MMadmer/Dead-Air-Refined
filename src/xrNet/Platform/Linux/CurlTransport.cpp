// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrNet/Transport.h"
#include "xrNet/Url.h"

#include <algorithm>
#include <utility>

#include <curl/curl.h>

namespace
{
// Taken from the connection ahead of the reader; past it the transfer is paused.
constexpr std::size_t PieceBytes = 256 * 1024;

// A stop wakes a wait at once: this only bounds the wait for a timer of the library's own.
constexpr int PollMs = 1000;

template <auto Free>
struct Freed
{
    void operator()(auto* object) const { Free(object); }
};
using Easy = std::unique_ptr<CURL, Freed<curl_easy_cleanup>>;
using Multi = std::unique_ptr<CURLM, Freed<curl_multi_cleanup>>;
using List = std::unique_ptr<curl_slist, Freed<curl_slist_free_all>>;

long milliseconds(std::chrono::milliseconds time) { return static_cast<long>(time.count()); }
long seconds(std::chrono::milliseconds time) { return std::max(1l, static_cast<long>(time.count() / 1000)); }

class CurlResponse final : public Net::Response
{
public:
    CurlResponse(CURLM* multi, std::stop_token cancel) : m_multi(multi), m_easy(curl_easy_init()), m_cancel(std::move(cancel)) {}

    ~CurlResponse() override
    {
        if (m_added)
            curl_multi_remove_handle(m_multi, m_easy.get());
    }

    Net::Failure Open(const Net::SessionOptions& options, const Net::Url& address, Net::Request request)
    {
        using Net::Failure;
        if (!m_easy)
            return Failure::Unavailable;
        m_body = std::move(request.body);
        // A body is told by its length, an empty one too, for the methods that carry one.
        const bool post = !m_body.empty() || request.method == "POST" || request.method == "PUT" || request.method == "PATCH";
        const bool redirects = options.redirects;
        const Net::Timeouts& timeouts = request.timeouts ? *request.timeouts : options.timeouts;

        // An empty value takes away a header of the library's own.
        AddHeader("Expect:");
        if (post)
            AddHeader("Content-Type:");
        for (const Net::Header& header : request.headers)
            AddHeader(header.name + ": " + header.value);

        const char* const protocols = address.Secure() ? "https" : "http,https";
        bool ok = m_lines != nullptr;
        const auto set = [&](CURLoption option, auto value) { ok = ok && curl_easy_setopt(m_easy.get(), option, value) == CURLE_OK; };
        set(CURLOPT_URL, request.url.c_str());
        set(CURLOPT_USERAGENT, options.agent.c_str());
        set(CURLOPT_HTTPHEADER, m_lines.get());
        set(CURLOPT_PROTOCOLS_STR, protocols);
        set(CURLOPT_REDIR_PROTOCOLS_STR, protocols);
        set(CURLOPT_FOLLOWLOCATION, redirects ? 1l : 0l);
        set(CURLOPT_MAXREDIRS, 10l);
        set(CURLOPT_NOSIGNAL, 1l);
        set(CURLOPT_CONNECTTIMEOUT_MS, milliseconds(timeouts.resolve + timeouts.connect));
        set(CURLOPT_LOW_SPEED_LIMIT, 1l);
        set(CURLOPT_LOW_SPEED_TIME, seconds(timeouts.receive));
        set(CURLOPT_PRIVATE, this);
        set(CURLOPT_WRITEDATA, this);
        set(CURLOPT_WRITEFUNCTION, static_cast<curl_write_callback>(&CurlResponse::Arrived));
        if (request.method == "HEAD")
            set(CURLOPT_NOBODY, 1l);
        else if (post)
        {
            set(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(m_body.size()));
            set(CURLOPT_POSTFIELDS, m_body.data());
        }
        // A method that is named is kept through every redirect; a POST of the library's own becomes a GET where a server asks for it.
        if (request.method != "HEAD" && request.method != (post ? "POST" : "GET"))
            set(CURLOPT_CUSTOMREQUEST, request.method.c_str());
        m_added = ok && curl_multi_add_handle(m_multi, m_easy.get()) == CURLM_OK;
        if (!m_added)
            return Failure::Request;

        // With the first bytes of the body, or with its end, the headers are complete.
        const Failure failure = Drive(Failure::Request);
        if (failure != Failure::None)
            return failure;
        long code = 0;
        const char* final = nullptr;
        curl_easy_getinfo(m_easy.get(), CURLINFO_RESPONSE_CODE, &code);
        curl_easy_getinfo(m_easy.get(), CURLINFO_EFFECTIVE_URL, &final);
        status = static_cast<unsigned>(code);
        if (final)
            url = final;
        for (curl_header* header = nullptr; (header = curl_easy_nextheader(m_easy.get(), CURLH_HEADER, -1, header)) != nullptr;)
            headers.push_back({header->name, header->value});
        return Failure::None;
    }

    Net::Failure Read(std::span<const std::uint8_t>& piece) override
    {
        piece = {};
        const Net::Failure failure = Drive(Net::Failure::Transfer);
        m_piece.clear();
        if (failure != Net::Failure::None)
            return failure;
        m_piece.swap(m_arrived);
        piece = m_piece;
        return failure;
    }

    void Finished(CURLcode result)
    {
        m_done = true;
        m_result = result;
    }

private:
    static std::size_t Arrived(char* data, std::size_t size, std::size_t count, void* context)
    {
        CurlResponse& self = *static_cast<CurlResponse*>(context);
        if (self.m_arrived.size() >= PieceBytes)
        {
            self.m_paused = true;
            return CURL_WRITEFUNC_PAUSE;
        }
        const auto* const bytes = reinterpret_cast<const std::uint8_t*>(data);
        self.m_arrived.insert(self.m_arrived.end(), bytes, bytes + size * count);
        return size * count;
    }

    void AddHeader(const std::string& line)
    {
        // The list that was given is returned on success, and stays as it was on a failure.
        if (curl_slist* const longer = curl_slist_append(m_lines.get(), line.c_str()))
        {
            static_cast<void>(m_lines.release());
            m_lines.reset(longer);
        }
    }

    // Carries the transfer on until a piece of the body is there or it has ended.
    Net::Failure Drive(Net::Failure otherwise)
    {
        const std::stop_callback wake(m_cancel, [this] { curl_multi_wakeup(m_multi); });
        while (m_arrived.empty() && !m_done)
        {
            if (m_cancel.stop_requested())
                return Net::Failure::Cancelled;
            if (std::exchange(m_paused, false))
                curl_easy_pause(m_easy.get(), CURLPAUSE_CONT);
            int running = 0;
            if (curl_multi_perform(m_multi, &running) != CURLM_OK)
                return otherwise;
            for (int left = 0; const CURLMsg* const message = curl_multi_info_read(m_multi, &left);)
            {
                CurlResponse* other = nullptr;
                curl_easy_getinfo(message->easy_handle, CURLINFO_PRIVATE, &other);
                if (message->msg == CURLMSG_DONE && other)
                    other->Finished(message->data.result);
            }
            if (m_arrived.empty() && !m_done && !m_paused && curl_multi_poll(m_multi, nullptr, 0, PollMs, nullptr) != CURLM_OK)
                return otherwise;
        }
        if (m_cancel.stop_requested())
            return Net::Failure::Cancelled;
        if (!m_arrived.empty() || m_result == CURLE_OK)
            return Net::Failure::None;
        if (otherwise == Net::Failure::Transfer)
            return otherwise;
        switch (m_result)
        {
        case CURLE_COULDNT_RESOLVE_HOST:
        case CURLE_COULDNT_RESOLVE_PROXY: return Net::Failure::Name;
        case CURLE_COULDNT_CONNECT: return Net::Failure::Connect;
        case CURLE_OPERATION_TIMEDOUT: return Net::Failure::Silence;
        case CURLE_SSL_CONNECT_ERROR: return Net::Failure::Secure;
        case CURLE_PEER_FAILED_VERIFICATION:
        case CURLE_SSL_CACERT_BADFILE:
        case CURLE_SSL_ISSUER_ERROR: return Net::Failure::Certificate;
        default: return otherwise;
        }
    }

    CURLM* m_multi;
    Easy m_easy;
    List m_lines;
    std::string m_body;
    std::stop_token m_cancel;
    std::vector<std::uint8_t> m_arrived;
    std::vector<std::uint8_t> m_piece;
    CURLcode m_result{};
    bool m_added{};
    bool m_paused{};
    bool m_done{};
};

// The user's own sign-in is a matter of the system's client: this one is told no credentials and sends none.
class CurlTransport final : public Net::Transport
{
public:
    explicit CurlTransport(const Net::SessionOptions& options) : m_options(options), m_multi(curl_multi_init()) {}

    bool Ready() const { return m_multi != nullptr; }

    std::unique_ptr<Net::Response> Send(
        const Net::Url& url, Net::Request request, std::stop_token cancel, Net::Failure& failure) override
    {
        auto response = std::make_unique<CurlResponse>(m_multi.get(), std::move(cancel));
        failure = response->Open(m_options, url, std::move(request));
        if (failure != Net::Failure::None)
            return {};
        return response;
    }

private:
    Net::SessionOptions m_options;
    Multi m_multi;
};
} // namespace

std::unique_ptr<Net::Transport> Net::OpenTransport(const SessionOptions& options)
{
    static const CURLcode started = curl_global_init(CURL_GLOBAL_DEFAULT);
    auto transport = started == CURLE_OK ? std::make_unique<CurlTransport>(options) : nullptr;
    if (!transport || !transport->Ready())
        return {};
    return transport;
}
