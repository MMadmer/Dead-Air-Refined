// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "BugReportService.h"
#include "BugReportConfig.h"
#include "GameClient.h"
#include "RemoteConfig.h"

#include "xrCore/Platform/File.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Text/CodePage.h"
#include "xrNet/Json.h"

#include <array>
#include <atomic>
#include <chrono>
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

void append_part(std::string& body, std::string_view boundary, std::string_view name, std::string_view value)
{
    body.append("--").append(boundary).append("\r\nContent-Disposition: form-data; name=\"").append(name);
    body.append("\"\r\nContent-Type: text/plain; charset=utf-8\r\n\r\n").append(value).append("\r\n");
}

// The report's archive as a part of the body.
bool append_attachment(std::string& body, std::string_view boundary, pcstr path)
{
    const Platform::FileMapping file(path);
    if (!file)
        return false;
    body.append("--").append(boundary);
    body.append("\r\nContent-Disposition: form-data; name=\"report\"; filename=\"diagnostic-report.zip\"\r\n"
                "Content-Type: application/zip\r\n\r\n");
    body.append(reinterpret_cast<const char*>(file.data()), file.size()).append("\r\n");
    return true;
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

    // No two reports of one computer share these.
    const u32 process = Platform::process_id();
    const auto moment = static_cast<unsigned long long>(std::chrono::steady_clock::now().time_since_epoch().count());
    char boundary[64]{};
    xr_sprintf(boundary, "----DeadAirRefined%08x%016llx", process, moment);
    char idempotency[48]{};
    xr_sprintf(idempotency, "game-%08x-%016llx", process, moment);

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

    const xr_string utf8Title = PageToUtf8(title);
    const xr_string utf8Description = PageToUtf8(description);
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

xr_string BugReportService::Message()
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
