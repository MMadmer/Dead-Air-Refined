// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "BugReportService.h"
#include "BugReportConfig.h"
#include "GameClient.h"
#include "RemoteConfig.h"
#include "xrNet/Json.h"

#include <array>
#include <atomic>
#include <mutex>
#include <thread>

namespace
{
struct ServiceState
{
    std::atomic<BugReportService::State> state{BugReportService::State::Idle};
    std::mutex messageMutex;
    xr_string message;
    std::jthread worker;
    std::atomic<BugReportService::Availability> availability{BugReportService::Availability::Unavailable};
    std::jthread availabilityWorker;
};

ServiceState& service()
{
    static ServiceState instance;
    return instance;
}

xr_string ansi_to_utf8(pcstr value)
{
    if (!value || !*value)
        return {};

    const int sourceLength = static_cast<int>(xr_strlen(value));
    const int wideLength = MultiByteToWideChar(CP_ACP, 0, value, sourceLength, nullptr, 0);
    if (wideLength <= 0)
        return {};

    std::wstring wide(static_cast<size_t>(wideLength), L'\0');
    MultiByteToWideChar(CP_ACP, 0, value, sourceLength, wide.data(), wideLength);

    const int utf8Length =
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (utf8Length <= 0)
        return {};

    xr_string result(static_cast<size_t>(utf8Length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), result.data(), utf8Length, nullptr, nullptr);
    return result;
}

void append_part(std::string& body, std::string_view boundary, std::string_view name, std::string_view value)
{
    body.append("--").append(boundary).append("\r\nContent-Disposition: form-data; name=\"").append(name);
    body.append("\"\r\nContent-Type: text/plain; charset=utf-8\r\n\r\n").append(value).append("\r\n");
}

// The report's archive as a part of the body.
bool append_attachment(std::string& body, std::string_view boundary, pcstr path)
{
    const HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;

    body.append("--").append(boundary);
    body.append("\r\nContent-Disposition: form-data; name=\"report\"; filename=\"diagnostic-report.zip\"\r\n"
                "Content-Type: application/zip\r\n\r\n");
    LARGE_INTEGER size{};
    bool read = GetFileSizeEx(file, &size) && size.QuadPart >= 0 && size.QuadPart <= std::numeric_limits<DWORD>::max();
    if (read)
    {
        const size_t start = body.size();
        const DWORD bytes = static_cast<DWORD>(size.QuadPart);
        body.resize(start + bytes);
        DWORD received = 0;
        read = !bytes || (ReadFile(file, body.data() + start, bytes, &received, nullptr) && received == bytes);
    }
    CloseHandle(file);
    body.append("\r\n");
    return read;
}

// The server's host and path: the services document's when they are well formed, else the build's own.
std::string endpoint()
{
    const xr_string host = RemoteConfig::Service("report_host");
    const bool hostOk = !host.empty() && host.size() <= 253 && host.find('.') != xr_string::npos &&
        host.front() != '-' && host.front() != '.' &&
        host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") == xr_string::npos;
    if (!hostOk && !host.empty())
        Msg("! [bug report] the services document's report_host is not a host name: %s", host.c_str());

    const xr_string path = RemoteConfig::Service("report_path");
    const bool pathOk = !path.empty() && path.size() <= 128 && path.front() == '/' &&
        path.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/_.-") == xr_string::npos;
    if (!pathOk && !path.empty())
        Msg("! [bug report] the services document's report_path is not a path: %s", path.c_str());

    std::string url = "https://";
    url.append(hostOk ? std::string_view(host) : BugReportConfig::Host);
    url.append(pathOk ? std::string_view(path) : BugReportConfig::SubmitPath);
    return url;
}

// What a refusal says of itself: the first "message" of the answer, wherever it lies.
const std::string& refusal(const Net::Json& answer)
{
    if (const std::string& message = answer.Text("message"); !message.empty())
        return message;
    for (const auto& [name, member] : answer.Members())
        if (const std::string& message = refusal(member); !message.empty())
            return message;
    for (const Net::Json& item : answer.Items())
        if (const std::string& message = refusal(item); !message.empty())
            return message;
    return answer.Text("message");
}

bool send_request(const xr_string& title, const xr_string& description, const xr_string& attachment, std::string& error)
{
    using namespace std::chrono_literals;
    const std::string token(BugReportConfig::UploadToken());
    if (token.empty())
    {
        error = "Upload token is not configured";
        return false;
    }

    char boundary[64]{};
    xr_sprintf(boundary, "----DeadAirRefined%08x%08x", GetCurrentProcessId(), static_cast<u32>(GetTickCount64()));
    char idempotency[48]{};
    xr_sprintf(idempotency, "game-%08x-%016llx", GetCurrentProcessId(), static_cast<unsigned long long>(GetTickCount64()));

    std::string body;
    append_part(body, boundary, "title", title);
    append_part(body, boundary, "description", description);
    append_part(body, boundary, "version", DeadAirRefined::Version);
    if (!attachment.empty() && !append_attachment(body, boundary, attachment.c_str()))
    {
        error = "The diagnostic report could not be read";
        return false;
    }
    body.append("--").append(boundary).append("--\r\n");

    Net::Client client = GameClient({5s, 10s, 15s, 15s});
    Net::Answer answer;
    const Net::Failure failure = Net::Exchange(client, {.url = endpoint(), .method = "POST",
        .headers = {{"Content-Type", std::string("multipart/form-data; boundary=") + boundary}, {"Authorization", "Bearer " + token},
            {"Idempotency-Key", idempotency}},
        .body = std::move(body)}, 64 * 1024, answer);
    if (answer.status == 201)
        return true;
    if (failure != Net::Failure::None)
        error = std::string("Network request failed: ") + Net::Describe(failure);
    else
    {
        if (const std::optional<Net::Json> json = Net::Json::Parse(answer.body))
            error = refusal(*json);
        if (error.empty())
            error = "Server returned HTTP " + std::to_string(answer.status);
    }
    return false;
}

bool check_availability(const std::stop_token& stop, const std::string& url)
{
    using namespace std::chrono_literals;
    Net::Client client = GameClient({3s, 5s, 5s, 5s});
    Net::Failure failure{};
    const std::unique_ptr<Net::Response> response = client.Send({.url = url, .method = "HEAD"}, stop, failure);
    return response && response->status >= 200 && response->status < 500;
}

void set_result(BugReportService::State state, xr_string message)
{
    ServiceState& instance = service();
    {
        std::lock_guard lock(instance.messageMutex);
        instance.message = std::move(message);
    }
    instance.state.store(state, std::memory_order_release);
}
}

bool BugReportService::Submit(pcstr title, pcstr description, pcstr attachmentPath)
{
    ServiceState& instance = service();
    if (instance.state.load(std::memory_order_acquire) == State::Sending)
        return false;

    const xr_string utf8Title = ansi_to_utf8(title);
    const xr_string utf8Description = ansi_to_utf8(description);
    const xr_string path = attachmentPath ? attachmentPath : "";

    {
        std::lock_guard lock(instance.messageMutex);
        instance.message.clear();
    }
    instance.state.store(State::Sending, std::memory_order_release);
    // A report on its way is not given up when the game closes: it is sent to its end, within the client's timeouts.
    // What escapes the thread ends the process: a failed allocation of the attachment's copy is a failed send, not a crash.
    instance.worker = std::jthread([utf8Title, utf8Description, path]
    {
        try
        {
            std::string error;
            const bool sent = send_request(utf8Title, utf8Description, path, error);
            set_result(sent ? State::Succeeded : State::Failed, xr_string(error));
        }
        catch (...)
        {
            set_result(State::Failed, "the report could not be sent");
        }
    });
    return true;
}

BugReportService::State BugReportService::GetState()
{
    return service().state.load(std::memory_order_acquire);
}

xr_string BugReportService::GetMessage()
{
    ServiceState& instance = service();
    std::lock_guard lock(instance.messageMutex);
    return instance.message;
}

void BugReportService::Reset()
{
    ServiceState& instance = service();
    if (instance.state.load(std::memory_order_acquire) == State::Sending)
        return;
    {
        std::lock_guard lock(instance.messageMutex);
        instance.message.clear();
    }
    instance.state.store(State::Idle, std::memory_order_release);
}

void BugReportService::CheckAvailability()
{
    ServiceState& instance = service();
    if (instance.availability.load(std::memory_order_acquire) == Availability::Checking)
        return;
    instance.availability.store(Availability::Checking, std::memory_order_release);
    instance.availabilityWorker = std::jthread([](const std::stop_token& stop)
    {
        ServiceState& instance = service();
        bool available = false;
        try
        {
            const std::string url = endpoint();
            available = check_availability(stop, url);
            Msg("* [bug report] %s: %s", url.c_str(), available ? "available" : "out of reach");
        }
        catch (...)
        {
        }
        instance.availability.store(available ? Availability::Available : Availability::Unavailable,
            std::memory_order_release);
    });
}

BugReportService::Availability BugReportService::GetAvailability()
{
    return service().availability.load(std::memory_order_acquire);
}
