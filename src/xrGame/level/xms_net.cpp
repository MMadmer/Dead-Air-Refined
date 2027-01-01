// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "level/xms_net.h"

#include "xrServices/GameClient.h"
#include "xrCore/Threading/OwnThread.h"
#include "xrCore/XMS/xms_catalog.h"
#include "xrCore/XMS/xms_netmark.h"
#include "xrScriptEngine/script_engine.hpp"

#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include "xrNet/Client.h"
#include "xrNet/Transport.h"
#include "xrNet/Url.h"

namespace
{
constexpr size_t kMaxAddress = 2048;
constexpr size_t kMaxBody = 256 * 1024;       // what a script sends
constexpr size_t kMaxAnswer = 4 * 1024 * 1024; // what it gets back
constexpr size_t kMaxHeaders = 16;
constexpr size_t kMaxHeaderValue = 1024;
constexpr size_t kMaxAnswerHeaders = 64;
constexpr u32 kMaxFlying = 4;   // requests on the wire at once
constexpr u32 kMaxWaiting = 32; // and queued behind them
constexpr u32 kDefaultSeconds = 20;
constexpr u32 kMaxSeconds = 60;

struct Job
{
    u32 id{};
    Net::Request request;
    std::chrono::milliseconds patience{};
    std::stop_source cancel;

    Net::Answer answer;
    pcstr error{};
};

struct Service
{
    std::mutex lock;
    std::deque<std::shared_ptr<Job>> waiting;
    xr_vector<std::shared_ptr<Job>> flying;
    xr_vector<std::shared_ptr<Job>> done;
    u32 nextId{1};
};

// Never destroyed: a request may still be on the wire when the process ends.
Service& service()
{
    static Service* instance = new Service;
    return *instance;
}

bool public_server(const Net::Url& url, xr_string& why);

pcstr reason_of(Net::Failure failure)
{
    switch (failure)
    {
    case Net::Failure::None: return nullptr;
    case Net::Failure::Unavailable:
    case Net::Failure::Address: return "the address cannot be asked";
    case Net::Failure::Name:
    case Net::Failure::Connect: return "could not connect";
    case Net::Failure::Secure:
    case Net::Failure::Certificate:
    case Net::Failure::Silence:
    case Net::Failure::Request: return "the request failed";
    case Net::Failure::Transfer: return "the answer was interrupted";
    case Net::Failure::TooLarge: return "the answer is larger than 4 MB";
    case Net::Failure::Cancelled: return "cancelled";
    }
    return "the request failed";
}

void run(Job& job)
{
    using namespace std::chrono_literals;
    // The player's Windows sign-in never answers a server; a redirect is the script's to follow,
    // through the same rule as any address; nothing is remembered between requests.
    Net::Client client({{.agent = GameAgent() + " (module script)", .timeouts = {5s, 10s, job.patience, job.patience},
                            .redirects = false, .credentials = false},
        [](const Net::Url& url)
        {
            xr_string why;
            return public_server(url, why);
        }});
    job.error = reason_of(Net::Exchange(client, std::move(job.request), kMaxAnswer, job.answer, job.cancel.get_token()));
}

void start_next_locked(Service& s);

void fly(std::shared_ptr<Job> job)
{
    Threading::OwnThread("Module request", [job] {
        try
        {
            run(*job);
        }
        catch (const std::exception&)
        {
            job->error = "the request failed";
        }
        Service& s = service();
        std::lock_guard guard(s.lock);
        std::erase(s.flying, job);
        s.done.push_back(job);
        start_next_locked(s);
    }).detach();
}

void start_next_locked(Service& s)
{
    while (s.flying.size() < kMaxFlying && !s.waiting.empty())
    {
        std::shared_ptr<Job> job = s.waiting.front();
        s.waiting.pop_front();
        s.flying.push_back(job);
        fly(job);
    }
}

bool token_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
}

bool iequal(std::string_view a, std::string_view b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
        return (x >= 'A' && x <= 'Z' ? x + 32 : x) == (y >= 'A' && y <= 'Z' ? y + 32 : y);
    });
}

// The rule of every address a script asks, for the address as the client reads it. A public server by its name: not this
// computer, not a device of the home network by its number, not a name only the local network knows.
bool public_server(const Net::Url& url, xr_string& why)
{
    // the catalog's QA asks its own mock on this computer
    if (!url.Secure() && XMS::Catalog::QaMode() && url.Loopback() && !url.user)
        return true;
    if (!url.Secure())
    {
        why = "the address is https:// and at most 2048 characters";
        return false;
    }
    if (url.user)
    {
        why = "an address carries no user name";
        return false;
    }
    if (url.port != 443 && url.port < 1024)
    {
        why = "the port is 443 or from 1024 to 65535";
        return false;
    }
    const std::string_view host = url.host;
    const size_t dot = host.rfind('.');
    const std::string_view last = dot == std::string_view::npos ? std::string_view() : host.substr(dot + 1);
    const bool named = dot != std::string_view::npos && dot && !last.empty() && host.front() != '-' &&
        host.find("..") == std::string_view::npos && std::ranges::all_of(host, [](char c) { return token_char(c) || c == '.'; }) &&
        std::ranges::all_of(last, [](char c) { return c >= 'a' && c <= 'z'; });
    const auto local = {"local", "localhost", "internal", "lan", "home", "arpa", "test", "invalid"};
    if (!named || std::ranges::find(local, last) != local.end())
    {
        why = "the host is a public server's name";
        return false;
    }
    return true;
}

// The lines a script gives are its own headers and nothing of the connection's.
bool own_headers(std::string_view text, Net::Headers& headers, xr_string& why)
{
    size_t count = 0;
    while (!text.empty())
    {
        const size_t end = text.find("\r\n");
        if (end == std::string_view::npos)
        {
            why = "a header is one line";
            return false;
        }
        const std::string_view line = text.substr(0, end);
        text.remove_prefix(end + 2);
        const size_t colon = line.find(": ");
        const std::string_view name = line.substr(0, colon);
        if (colon == std::string_view::npos || name.empty() || !std::all_of(name.begin(), name.end(), token_char))
        {
            why = "a header's name is letters, digits and '-'";
            return false;
        }
        const std::string_view value = line.substr(colon + 2);
        if (value.size() > kMaxHeaderValue || std::any_of(value.begin(), value.end(), [](char c) {
                return static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) >= 0x7f;
            }))
        {
            why = "a header's value is one line of at most 1024 plain characters";
            return false;
        }
        for (const std::string_view fixed : {"host", "content-length", "transfer-encoding", "connection", "upgrade",
                 "expect", "te", "trailer", "cookie", "user-agent", "proxy-authorization", "proxy-connection"})
            if (iequal(name, fixed))
            {
                why = xr_string("the header ") + xr_string(name) + " is the game's";
                return false;
            }
        if (++count > kMaxHeaders)
        {
            why = "at most 16 headers";
            return false;
        }
        headers.push_back({std::string(name), std::string(value)});
    }
    return true;
}

int refuse(lua_State* L, pcstr why)
{
    lua_pushnil(L);
    lua_pushstring(L, why);
    return 2;
}

// (url, method, headers, body, seconds) -> id | nil, why
int native_request(lua_State* L)
{
    size_t bodySize = 0, headerSize = 0;
    const pcstr url = luaL_checkstring(L, 1);
    const pcstr method = luaL_optstring(L, 2, "GET");
    const pcstr headers = luaL_optlstring(L, 3, "", &headerSize);
    const pcstr body = luaL_optlstring(L, 4, "", &bodySize);
    const lua_Number asked = luaL_optnumber(L, 5, 0);

    // Decided in a helper: no object of this frame is alive when the answer is pushed.
    struct Decision
    {
        static bool make(pcstr url, pcstr method, std::string_view headers, std::string_view body, double asked, u32& id,
            string256& why)
        {
            xr_string reason;
            const auto no = [&](const xr_string& text) {
                xr_strncpy(why, sizeof(why), text.c_str(), type_max<size_t>);
                return false;
            };
            if (!XMS::NetMark::AnyEnabledModuleUsesNetwork())
                return no("no enabled module carries the network mark");
            if (!XmsNet::PublicAddress(url, reason))
                return no(reason);
            bool known = false;
            for (const std::string_view verb : {"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD"})
                known = known || verb == method;
            if (!known)
                return no("the method is GET, POST, PUT, PATCH, DELETE or HEAD");
            if (body.size() > kMaxBody)
                return no("the body is larger than 256 KB");

            auto job = std::make_shared<Job>();
            if (!own_headers(headers, job->request.headers, reason))
                return no(reason);
            job->request.url = url;
            job->request.method = method;
            job->request.body = body;
            const double seconds = asked > 0 ? std::min(asked, double(kMaxSeconds)) : double(kDefaultSeconds);
            job->patience = std::chrono::milliseconds(u32(std::max(seconds, 1.0) * 1000.0));

            Service& s = service();
            std::lock_guard guard(s.lock);
            if (s.waiting.size() >= kMaxWaiting)
                return no("too many requests are waiting");
            job->id = id = s.nextId++;
            s.waiting.push_back(std::move(job));
            start_next_locked(s);
            return true;
        }
    };
    u32 id = 0;
    string256 why{};
    if (!Decision::make(url, method, std::string_view(headers, headerSize), std::string_view(body, bodySize), asked, id, why))
        return refuse(L, why);
    lua_pushnumber(L, id);
    return 1;
}

// (id): a request nobody waits for any more
int native_cancel(lua_State* L)
{
    const u32 id = u32(luaL_checknumber(L, 1));
    Service& s = service();
    std::lock_guard guard(s.lock);
    std::erase_if(s.waiting, [id](const std::shared_ptr<Job>& job) { return job->id == id; });
    for (const auto* list : {&s.flying, &s.done})
        for (const std::shared_ptr<Job>& job : *list)
            if (job->id == id)
                job->cancel.request_stop();
    return 0;
}

// () -> true | false, why
int native_allowed(lua_State* L)
{
    if (XMS::NetMark::AnyEnabledModuleUsesNetwork())
    {
        lua_pushboolean(L, 1);
        return 1;
    }
    lua_pushboolean(L, 0);
    lua_pushliteral(L, "no enabled module carries the network mark");
    return 2;
}
} // namespace

bool XmsNet::PublicAddress(pcstr url, xr_string& why)
{
    const std::string_view text(url ? url : "");
    Net::Url address;
    if (text.size() > kMaxAddress || !XMS::Protect::WebAddress(url) || !Net::ParseUrl(text, address))
    {
        why = "the address is https:// and at most 2048 characters";
        return false;
    }
    return public_server(address, why);
}

void XmsNet::Register(lua_State* L)
{
    lua_register(L, "xms_native_http_request", native_request);
    lua_register(L, "xms_native_http_cancel", native_cancel);
    lua_register(L, "xms_native_http_allowed", native_allowed);
}

void XmsNet::Pump()
{
    Service& s = service();
    xr_vector<std::shared_ptr<Job>> done;
    {
        std::lock_guard guard(s.lock);
        if (s.done.empty())
            return;
        done.swap(s.done);
    }
    lua_State* L = GEnv.ScriptEngine ? GEnv.ScriptEngine->lua() : nullptr;
    if (!L)
        return;
    for (const std::shared_ptr<Job>& job : done)
    {
        if (job->cancel.stop_requested())
            continue;
        const int top = lua_gettop(L);
        lua_getglobal(L, "xms");
        if (lua_istable(L, -1))
        {
            lua_getfield(L, -1, "_http_done");
            if (lua_isfunction(L, -1))
            {
                lua_pushnumber(L, job->id);
                const Net::Answer& answer = job->answer;
                lua_pushboolean(L, !job->error && answer.status >= 200 && answer.status < 300);
                lua_pushnumber(L, answer.status);
                lua_pushlstring(L, answer.body.data(), answer.body.size());
                lua_pushstring(L, job->error);
                lua_newtable(L);
                size_t told = 0;
                for (const auto& [name, value] : answer.headers)
                {
                    if (++told > kMaxAnswerHeaders)
                        break;
                    std::string key = name;
                    for (char& c : key)
                        c = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
                    lua_pushlstring(L, value.data(), value.size());
                    lua_setfield(L, -2, key.c_str());
                }
                if (lua_pcall(L, 6, 0, 0) != 0)
                    Msg("! XMS: a script failed on the answer to its request: %s", lua_tostring(L, -1));
            }
        }
        lua_settop(L, top);
    }
}
