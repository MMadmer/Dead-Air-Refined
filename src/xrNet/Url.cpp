// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Url.h"

#include <algorithm>
#include <charconv>

namespace
{
bool host_name(std::string_view host)
{
    return !host.empty() && std::ranges::all_of(host, [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_';
    });
}

bool host_number(std::string_view host)
{
    return !host.empty() && std::ranges::all_of(host, [](char c)
    {
        return (c >= 'a' && c <= 'f') || (c >= '0' && c <= '9') || c == ':' || c == '.';
    });
}

std::string lowered(std::string_view text)
{
    std::string out(text);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return out;
}

bool loopback(std::string_view text, Net::Url& url)
{
    return Net::ParseUrl(text, url) && !url.Secure() && !url.user && url.Loopback();
}
} // namespace

bool Net::ParseUrl(std::string_view text, Url& url)
{
    url = {};
    // Parsers disagree about where an address with one of these ends.
    if (std::ranges::any_of(text, [](char c) { return static_cast<unsigned char>(c) <= 0x20 || c == 0x7f || c == '\\'; }))
        return false;
    const std::size_t colon = text.find("://");
    if (colon == std::string_view::npos)
        return false;
    url.scheme = lowered(text.substr(0, colon));
    if (url.scheme != "https" && url.scheme != "http")
        return false;
    url.port = url.Secure() ? 443 : 80;
    text.remove_prefix(colon + 3);

    const std::size_t end = std::min(text.find_first_of("/?#"), text.size());
    std::string_view authority = text.substr(0, end);
    if (const std::size_t at = authority.rfind('@'); at != std::string_view::npos)
    {
        url.user = true;
        authority.remove_prefix(at + 1);
    }
    std::string_view port;
    if (authority.starts_with('['))
    {
        const std::size_t close = authority.find(']');
        if (close == std::string_view::npos)
            return false;
        url.host = lowered(authority.substr(1, close - 1));
        port = authority.substr(close + 1);
        if (!host_number(url.host))
            return false;
    }
    else
    {
        const std::size_t mark = std::min(authority.find(':'), authority.size());
        url.host = lowered(authority.substr(0, mark));
        port = authority.substr(mark);
        if (!host_name(url.host))
            return false;
    }
    if (!port.empty())
    {
        const auto [last, failure] = std::from_chars(port.data() + 1, port.data() + port.size(), url.port);
        if (port.front() != ':' || failure != std::errc{} || last != port.data() + port.size() || !url.port)
            return false;
    }

    text.remove_prefix(end);
    url.target = text.substr(0, text.find('#'));
    if (!url.target.starts_with('/'))
        url.target.insert(url.target.begin(), '/');
    return true;
}

bool Net::LoopbackAddress(std::string_view text)
{
    Url url;
    return loopback(text, url);
}

std::string Net::LoopbackBase(std::string_view text)
{
    Url url;
    if (!loopback(text, url))
        return {};
    const bool number = url.host.find(':') != std::string::npos;
    return "http://" + (number ? "[" + url.host + "]" : url.host) + ":" + std::to_string(url.port);
}
