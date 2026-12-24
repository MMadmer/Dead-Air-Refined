// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "HttpClient.h"

#include <algorithm>
#include <charconv>
#include <cwchar>
#include <string_view>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")

namespace
{
// Silence, not total time: a large asset on a slow line takes an hour, two minutes without a
// single byte is a dead connection.
constexpr int IdleTimeoutMs = 120 * 1000;

// Cancellation has to feel immediate, so every wait is cut into slices this long.
constexpr DWORD CancelPollMs = 200;

constexpr std::uint32_t TransferBuffer = 256 * 1024;
} // namespace

namespace HttpClient
{
std::wstring Widen(const std::string& utf8)
{
    if (utf8.empty())
        return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), result.data(), size);
    return result;
}

std::string Narrow(const std::wstring& value)
{
    if (value.empty())
        return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
    return result;
}

bool PauseBeforeRetry(unsigned failures, const std::atomic_bool& cancel)
{
    const DWORD milliseconds = 1000u << std::min(failures - 1, 5u);
    for (DWORD elapsed = 0; elapsed < milliseconds; elapsed += CancelPollMs)
    {
        if (cancel.load(std::memory_order_acquire))
            return false;
        Sleep(std::min(CancelPollMs, milliseconds - elapsed));
    }
    return !cancel.load(std::memory_order_acquire);
}

Session::~Session()
{
    if (m_session)
        WinHttpCloseHandle(m_session);
}

void* Session::Handle(std::string& error)
{
    if (m_session)
        return m_session;
    m_session = WinHttpOpen(L"DeadAirRefined/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0);
    if (!m_session)
    {
        error = "the HTTP client could not start";
        return nullptr;
    }
    // Only the last one measures silence during a transfer; the rest stay short.
    WinHttpSetTimeouts(m_session, 10000, 15000, 30000, IdleTimeoutMs);
    return m_session;
}

Request::~Request()
{
    if (m_request)
        WinHttpCloseHandle(m_request);
    if (m_connection)
        WinHttpCloseHandle(m_connection);
}

bool Request::Send(Session& session, const std::wstring& url, std::uint64_t begin, std::uint64_t end, std::string& error)
{
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = static_cast<DWORD>(-1);
    parts.dwUrlPathLength = static_cast<DWORD>(-1);
    parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts))
    {
        error = "the download URL could not be parsed";
        return false;
    }
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    // The storage address a release download redirects to carries a long signed query.
    std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.dwExtraInfoLength)
        path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);

    void* const handle = session.Handle(error);
    if (!handle)
        return false;
    m_connection = WinHttpConnect(handle, host.c_str(), parts.nPort, 0);
    if (!m_connection)
    {
        error = "the download host could not be reached";
        return false;
    }
    m_request = WinHttpOpenRequest(m_connection, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!m_request)
    {
        error = "the download request could not be created";
        return false;
    }
    if (begin || end)
    {
        const std::wstring range = L"Range: bytes=" + std::to_wstring(begin) + L"-" + (end ? std::to_wstring(end - 1) : L"");
        WinHttpAddRequestHeaders(m_request, range.c_str(), static_cast<DWORD>(range.size()), WINHTTP_ADDREQ_FLAG_ADD);
    }
    if (!WinHttpSendRequest(m_request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(m_request, nullptr))
    {
        error = "the download did not start";
        return false;
    }
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (!WinHttpQueryHeaders(m_request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
            &status, &size, WINHTTP_NO_HEADER_INDEX))
    {
        error = "the download response could not be read";
        return false;
    }
    m_status = status;
    return true;
}

std::wstring Request::Header(unsigned query) const
{
    DWORD size = 0;
    WinHttpQueryHeaders(m_request, query, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size, WINHTTP_NO_HEADER_INDEX);
    if (!size || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return {};
    std::wstring value(size / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(m_request, query, WINHTTP_HEADER_NAME_BY_INDEX, value.data(), &size, WINHTTP_NO_HEADER_INDEX))
        return {};
    value.resize(std::wcslen(value.c_str()));
    return value;
}

std::uint64_t Request::ContentLength() const
{
    return std::wcstoull(Header(WINHTTP_QUERY_CONTENT_LENGTH).c_str(), nullptr, 10);
}

// `Content-Range: bytes <start>-<end>/<total>`
bool Request::ContentRange(std::uint64_t& start, std::uint64_t& total) const
{
    const std::string value = Narrow(Header(WINHTTP_QUERY_CONTENT_RANGE));
    const std::size_t bytes = value.find("bytes ");
    if (bytes == std::string::npos)
        return false;
    const std::size_t dash = value.find('-', bytes);
    const std::size_t slash = value.find('/', bytes);
    if (dash == std::string::npos || slash == std::string::npos || dash > slash)
        return false;
    const auto number = [](std::string_view text, std::uint64_t& out)
    {
        const auto [end, failure] = std::from_chars(text.data(), text.data() + text.size(), out);
        return failure == std::errc{} && end == text.data() + text.size();
    };
    return number(std::string_view(value).substr(bytes + 6, dash - bytes - 6), start) &&
        number(std::string_view(value).substr(slash + 1), total);
}

std::wstring Request::FinalUrl() const
{
    DWORD size = 0;
    WinHttpQueryOption(m_request, WINHTTP_OPTION_URL, nullptr, &size);
    if (!size)
        return {};
    std::wstring value(size / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryOption(m_request, WINHTTP_OPTION_URL, value.data(), &size))
        return {};
    value.resize(std::wcslen(value.c_str()));
    return value;
}

bool Request::Read(void* buffer, std::uint32_t capacity, std::uint32_t& read)
{
    DWORD count = 0;
    const bool ok = WinHttpReadData(m_request, buffer, capacity, &count) != FALSE;
    read = count;
    return ok;
}

Outcome FetchRange(Session& session, Asset& asset, std::uint64_t begin, std::uint64_t end,
    const std::function<bool(const std::uint8_t* data, std::size_t size)>& sink, const std::atomic_bool& cancel,
    std::string& error)
{
    std::vector<std::uint8_t> buffer(static_cast<std::size_t>(std::min<std::uint64_t>(TransferBuffer, end - begin)));
    const bool fromStart = !begin;
    if (asset.size)
        end = std::min(end, asset.size);
    unsigned failures = 0;
    while (begin < end)
    {
        if (cancel.load(std::memory_order_acquire) ||
            (failures && failures != MaximumAttempts && !PauseBeforeRetry(failures, cancel)))
        {
            error = "cancelled";
            return Outcome::Cancelled;
        }
        if (failures == MaximumAttempts)
            return Outcome::Failed;

        Request request;
        const bool viaDirect = !asset.direct.empty();
        if (!request.Send(session, viaDirect ? asset.direct : asset.url, begin, end, error))
        {
            asset.direct.clear();
            ++failures;
            continue;
        }
        std::uint64_t start = 0;
        std::uint64_t total = 0;
        const bool partial = request.Status() == 206 && request.ContentRange(start, total);
        if (!asset.size && (asset.size = partial ? total : request.Status() == 200 ? request.ContentLength() : 0) != 0)
            end = std::min(end, asset.size);
        const bool whole = fromStart && end == asset.size;
        // A server without ranges sends the whole asset every time: what was taken of it is passed over.
        std::uint64_t passed = 0;
        if (whole && request.Status() == 200 && (!request.ContentLength() || request.ContentLength() == asset.size))
            passed = begin;
        else if (!partial || start != begin || total != asset.size)
        {
            error = "the download returned HTTP " + std::to_string(request.Status());
            if (viaDirect)
            {
                asset.direct.clear();
                continue;
            }
            if (request.Status() == 200)
                return Outcome::NoRanges;
            if (request.Status() == 404)
                return Outcome::NotFound;
            ++failures;
            continue;
        }
        if (!viaDirect)
            asset.direct = request.FinalUrl();

        while (begin < end)
        {
            std::uint32_t read = 0;
            const std::uint32_t want =
                static_cast<std::uint32_t>(std::min<std::uint64_t>(buffer.size(), passed ? passed : end - begin));
            if (cancel.load(std::memory_order_acquire))
                break;
            if (!request.Read(buffer.data(), want, read) || !read)
            {
                error = "the transfer was interrupted";
                ++failures;
                break;
            }
            if (passed)
            {
                passed -= read;
                continue;
            }
            if (!sink(buffer.data(), read))
                return Outcome::Rejected;
            begin += read;
            failures = 0;
        }
    }
    // What an attempt before failed with no longer describes anything.
    error.clear();
    return Outcome::Done;
}
} // namespace HttpClient
