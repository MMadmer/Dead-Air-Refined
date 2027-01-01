// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrNet/Transport.h"
#include "xrNet/Url.h"

#include <algorithm>
#include <condition_variable>
#include <mutex>

#include <windows.h>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace
{
constexpr DWORD PieceBytes = 256 * 1024;
constexpr DWORD FirstPieceBytes = 16 * 1024;
constexpr DWORD LeastPieceBytes = 4 * 1024;

std::wstring widen(std::string_view text)
{
    const int size = static_cast<int>(text.size());
    std::wstring out(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), size, nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), size, out.data(), static_cast<int>(out.size()));
    return out;
}

std::string narrow(std::wstring_view text)
{
    const int size = static_cast<int>(text.size());
    std::string out(
        static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, text.data(), size, nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), size, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
    return out;
}

void set_timeouts(HINTERNET handle, const Net::Timeouts& timeouts)
{
    WinHttpSetTimeouts(handle, static_cast<int>(timeouts.resolve.count()), static_cast<int>(timeouts.connect.count()),
        static_cast<int>(timeouts.send.count()), static_cast<int>(timeouts.receive.count()));
}

// What a request and WinHTTP's own threads share. WinHTTP reads the body and writes the buffer until it says that the request's
// handle is closed, so it holds the exchange until then, whoever has given up waiting.
struct Exchange
{
    std::mutex lock;
    std::condition_variable_any changed;
    bool done{};
    DWORD error{};
    DWORD received{};
    bool distrusted{}; // the handshake failed over the certificate
    std::string body;
    std::unique_ptr<std::uint8_t[]> buffer = std::make_unique_for_overwrite<std::uint8_t[]>(PieceBytes);
};

void CALLBACK on_status(HINTERNET, DWORD_PTR context, DWORD status, LPVOID information, DWORD length)
{
    auto* const held = reinterpret_cast<std::shared_ptr<Exchange>*>(context);
    if (!held)
        return;
    // Kept to the end of the call: with `done` the waiting thread may close the handle, and the closing gives up `held`.
    const std::shared_ptr<Exchange> kept = *held;
    Exchange& exchange = *kept;
    std::unique_lock guard(exchange.lock);
    switch (status)
    {
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: exchange.received = length; break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
        exchange.error = static_cast<const WINHTTP_ASYNC_RESULT*>(information)->dwError;
        break;
    // Told before the error, which is one for every handshake that fails.
    case WINHTTP_CALLBACK_STATUS_SECURE_FAILURE:
        exchange.distrusted = (*static_cast<const DWORD*>(information) & ~WINHTTP_CALLBACK_STATUS_FLAG_SECURITY_CHANNEL_ERROR) != 0;
        return;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: delete held; return;
    default: return;
    }
    exchange.done = true;
    guard.unlock();
    exchange.changed.notify_all();
}

class WinHttpResponse final : public Net::Response
{
public:
    WinHttpResponse(std::stop_token cancel) : m_cancel(std::move(cancel)) {}

    ~WinHttpResponse() override
    {
        if (m_request)
            WinHttpCloseHandle(m_request);
        if (m_connection)
            WinHttpCloseHandle(m_connection);
    }

    Net::Failure Open(HINTERNET session, const Net::SessionOptions& options, const Net::Url& address, Net::Request request)
    {
        using Net::Failure;
        m_connection = WinHttpConnect(session, widen(address.host).c_str(), address.port, 0);
        m_request = m_connection ?
            WinHttpOpenRequest(m_connection, widen(request.method).c_str(), widen(address.target).c_str(), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, address.Secure() ? WINHTTP_FLAG_SECURE : 0) :
            nullptr;
        if (!m_request)
            return Failure::Connect;
        if (request.timeouts)
            set_timeouts(m_request, *request.timeouts);
        DWORD features = WINHTTP_DISABLE_COOKIES;
        if (!options.redirects)
            features |= WINHTTP_DISABLE_REDIRECTS;
        if (!options.credentials)
        {
            features |= WINHTTP_DISABLE_AUTHENTICATION;
            DWORD logon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
            if (!WinHttpSetOption(m_request, WINHTTP_OPTION_AUTOLOGON_POLICY, &logon, sizeof(logon)))
                return Failure::Request;
        }
        if (!WinHttpSetOption(m_request, WINHTTP_OPTION_DISABLE_FEATURE, &features, sizeof(features)))
            return Failure::Request;
        for (const Net::Header& header : request.headers)
        {
            const std::wstring line = widen(header.name + ": " + header.value);
            if (!WinHttpAddRequestHeaders(m_request, line.c_str(), static_cast<DWORD>(line.size()),
                    WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE))
                return Failure::Request;
        }

        // WinHTTP's share is given up by the callback, once it is certain to be called.
        m_exchange->body = std::move(request.body);
        auto held = std::make_unique<std::shared_ptr<Exchange>>(m_exchange);
        auto context = reinterpret_cast<DWORD_PTR>(held.get());
        if (!WinHttpSetOption(m_request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)) ||
            WinHttpSetStatusCallback(m_request, on_status,
                WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES | WINHTTP_CALLBACK_FLAG_SECURE_FAILURE,
                0) == WINHTTP_INVALID_STATUS_CALLBACK)
            return Failure::Request;
        static_cast<void>(held.release());

        std::string& body = m_exchange->body;
        const auto size = static_cast<DWORD>(body.size());
        Failure failure = Wait(WinHttpSendRequest(m_request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            size ? body.data() : WINHTTP_NO_REQUEST_DATA, size, size, context), Failure::Request);
        if (failure == Failure::None)
            failure = Wait(WinHttpReceiveResponse(m_request, nullptr), Failure::Request);
        if (failure != Failure::None)
            return failure;

        DWORD code = 0;
        DWORD bytes = sizeof(code);
        if (!WinHttpQueryHeaders(m_request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                &code, &bytes, WINHTTP_NO_HEADER_INDEX))
            return Failure::Request;
        status = code;
        ReadHeaders();
        ReadUrl();
        return Failure::None;
    }

    Net::Failure Read(std::span<const std::uint8_t>& piece) override
    {
        piece = {};
        if (m_cancel.stop_requested())
            return Net::Failure::Cancelled;
        // WinHTTP gives a piece when all of it is there, so a piece is what the line carries in a part of a second: whoever reads
        // a slow line hears of it, and a connection that drops takes little with it.
        using namespace std::chrono_literals;
        const auto began = std::chrono::steady_clock::now();
        const Net::Failure failure =
            Wait(WinHttpReadData(m_request, m_exchange->buffer.get(), m_piece, nullptr), Net::Failure::Transfer);
        const auto took = std::chrono::steady_clock::now() - began;
        if (took < 100ms)
            m_piece = std::min(m_piece * 2, PieceBytes);
        else if (took > 400ms)
            m_piece = std::max(m_piece / 2, LeastPieceBytes);
        if (failure == Net::Failure::None)
            piece = {m_exchange->buffer.get(), m_exchange->received};
        return failure;
    }

private:
    // The end of the call that was just started. `otherwise` is what its failure means.
    Net::Failure Wait(BOOL started, Net::Failure otherwise)
    {
        DWORD error = started ? ERROR_SUCCESS : GetLastError();
        bool distrusted = false;
        if (started)
        {
            std::unique_lock guard(m_exchange->lock);
            if (!m_exchange->changed.wait(guard, m_cancel, [this] { return m_exchange->done; }))
                return Net::Failure::Cancelled;
            m_exchange->done = false;
            error = m_exchange->error;
            distrusted = m_exchange->distrusted;
        }
        if (error == ERROR_SUCCESS)
            return Net::Failure::None;
        if (otherwise == Net::Failure::Transfer)
            return otherwise;
        switch (error)
        {
        case ERROR_WINHTTP_NAME_NOT_RESOLVED: return Net::Failure::Name;
        case ERROR_WINHTTP_CANNOT_CONNECT: return Net::Failure::Connect;
        case ERROR_WINHTTP_TIMEOUT: return Net::Failure::Silence;
        case ERROR_WINHTTP_SECURE_FAILURE: return distrusted ? Net::Failure::Certificate : Net::Failure::Secure;
        default: return otherwise;
        }
    }

    void ReadHeaders()
    {
        DWORD bytes = 0;
        WinHttpQueryHeaders(m_request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &bytes,
            WINHTTP_NO_HEADER_INDEX);
        std::wstring raw(bytes / sizeof(wchar_t), L'\0');
        if (raw.empty() || !WinHttpQueryHeaders(m_request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                raw.data(), &bytes, WINHTTP_NO_HEADER_INDEX))
            return;
        const std::string text = narrow(raw);
        // The first line is the status.
        for (std::size_t end = text.find("\r\n"); end != std::string::npos;)
        {
            const std::size_t start = end + 2;
            end = text.find("\r\n", start);
            const std::string_view line = std::string_view(text).substr(start, end - start);
            const std::size_t colon = line.find(':');
            if (!colon || colon == std::string_view::npos)
                continue;
            const std::size_t value = std::min(line.find_first_not_of(" \t", colon + 1), line.size());
            headers.push_back({std::string(line.substr(0, colon)), std::string(line.substr(value))});
        }
    }

    void ReadUrl()
    {
        DWORD bytes = 0;
        WinHttpQueryOption(m_request, WINHTTP_OPTION_URL, nullptr, &bytes);
        std::wstring raw(bytes / sizeof(wchar_t), L'\0');
        if (!raw.empty() && WinHttpQueryOption(m_request, WINHTTP_OPTION_URL, raw.data(), &bytes))
            url = narrow(raw.c_str());
    }

    std::stop_token m_cancel;
    HINTERNET m_connection{};
    HINTERNET m_request{};
    DWORD m_piece{FirstPieceBytes};
    std::shared_ptr<Exchange> m_exchange = std::make_shared<Exchange>();
};

class WinHttpTransport final : public Net::Transport
{
public:
    explicit WinHttpTransport(const Net::SessionOptions& options) : m_options(options)
    {
        m_session = WinHttpOpen(widen(options.agent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
        if (!m_session)
            return;
        set_timeouts(m_session, options.timeouts);
        // Without it every IPv6 address that leads nowhere has the whole wait for a connection before IPv4 is tried. A Windows older
        // than 1903 does not know the option and goes on as it was.
        BOOL fast = TRUE;
        WinHttpSetOption(m_session, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &fast, sizeof(fast));
    }

    ~WinHttpTransport() override
    {
        if (m_session)
            WinHttpCloseHandle(m_session);
    }

    bool Ready() const { return m_session; }

    std::unique_ptr<Net::Response> Send(
        const Net::Url& url, Net::Request request, std::stop_token cancel, Net::Failure& failure) override
    {
        auto response = std::make_unique<WinHttpResponse>(std::move(cancel));
        failure = response->Open(m_session, m_options, url, std::move(request));
        if (failure != Net::Failure::None)
            return {};
        return response;
    }

private:
    Net::SessionOptions m_options;
    HINTERNET m_session{};
};
} // namespace

std::unique_ptr<Net::Transport> Net::OpenTransport(const SessionOptions& options)
{
    auto transport = std::make_unique<WinHttpTransport>(options);
    if (!transport->Ready())
        return {};
    return transport;
}
