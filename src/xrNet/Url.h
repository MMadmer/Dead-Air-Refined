// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// An address, read in one place: what a rule judges is exactly what a request is sent to.

#include <cstdint>
#include <string>
#include <string_view>

namespace Net
{
struct Url
{
    std::string scheme; // "http" or "https"
    std::string host;   // lower case; an IPv6 address without its brackets
    std::uint16_t port{};
    std::string target; // the path with its query, "/" at the least
    bool user{};        // a user is named before the host

    bool Secure() const { return scheme == "https"; }
    // This computer, by its number or by its one reserved name.
    bool Loopback() const { return host == "127.0.0.1" || host == "::1" || host == "localhost"; }
};

// False for anything but a well-formed http or https address. A fragment is no part of a request and is left out.
bool ParseUrl(std::string_view text, Url& url);

// Plain http to this computer: what a test may put in the place of a service. The host is judged as it is parsed: the text
// "http://127.0.0.1:@evil.example/" starts with the right characters and points somewhere else.
bool LoopbackAddress(std::string_view text);

// The address of a test's server, "http://<host>:<port>", or nothing when `text` is not a loopback address.
std::string LoopbackBase(std::string_view text);
} // namespace Net
