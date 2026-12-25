// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Report.h"

#include "xrCore/Platform/File.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Platform/WideText.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdarg>
#include <cstdio>

namespace Report
{
namespace
{
void replace_case_insensitive(xr_string& text, std::string_view value, std::string_view replacement)
{
    if (value.empty())
        return;

    auto begin = text.begin();
    while (begin != text.end())
    {
        const auto found = std::search(begin, text.end(), value.begin(), value.end(),
            [](unsigned char left, unsigned char right)
            {
                return std::tolower(left) == std::tolower(right);
            });
        if (found == text.end())
            break;
        const size_t offset = static_cast<size_t>(found - text.begin());
        text.replace(offset, value.size(), replacement);
        begin = text.begin() + static_cast<ptrdiff_t>(offset + replacement.size());
    }
}

bool looks_like_ipv4(std::string_view token)
{
    size_t segments = 0;
    size_t digits = 0;
    u32 value = 0;
    for (const unsigned char character : token)
    {
        if (std::isdigit(character))
        {
            value = value * 10 + character - '0';
            if (++digits > 3 || value > 255)
                return false;
        }
        else if (character == '.')
        {
            if (!digits)
                return false;
            ++segments;
            digits = 0;
            value = 0;
        }
        else if (character == ':' && segments == 3 && digits)
            return true;
        else
            return false;
    }
    return segments == 3 && digits;
}

bool looks_like_network_token(std::string_view token)
{
    while (!token.empty() && strchr("[](){}<>'\"", token.front()))
        token.remove_prefix(1);
    while (!token.empty() && strchr("[](){}<>'\".,;", token.back()))
        token.remove_suffix(1);
    if (token.empty())
        return false;

    const size_t at = token.find('@');
    if (at != std::string_view::npos && at && at + 1 < token.size() &&
        token.find('.', at) != std::string_view::npos)
    {
        return true;
    }
    if (looks_like_ipv4(token))
        return true;

    size_t colons = 0;
    bool onlyAddressCharacters = true;
    for (const unsigned char character : token)
    {
        colons += character == ':';
        onlyAddressCharacters &= std::isxdigit(character) || character == ':' || character == '%';
    }
    return token.size() >= 7 && colons >= 2 && onlyAddressCharacters;
}

void redact_network_tokens(xr_string& line)
{
    size_t offset = 0;
    while (offset < line.size())
    {
        while (offset < line.size() && std::isspace(static_cast<unsigned char>(line[offset])))
            ++offset;
        const size_t begin = offset;
        while (offset < line.size() && !std::isspace(static_cast<unsigned char>(line[offset])))
            ++offset;
        if (begin != offset && looks_like_network_token(
                std::string_view(line).substr(begin, offset - begin)))
        {
            line.replace(begin, offset - begin, "<network>");
            offset = begin + xr_strlen("<network>");
        }
    }
}

void redact_save_names(xr_string& line)
{
    xr_string lower = line;
    std::ranges::transform(lower, lower.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    constexpr std::array suffixes{".scop", ".scoc", ".scov", ".sav", ".save"};
    for (const std::string_view suffix : suffixes)
    {
        size_t found = lower.find(suffix);
        while (found != xr_string::npos)
        {
            size_t begin = found;
            while (begin && !std::isspace(static_cast<unsigned char>(line[begin - 1])) &&
                !strchr("\"'=()[]", line[begin - 1]))
            {
                --begin;
            }
            size_t end = found + suffix.size();
            line.replace(begin, end - begin, "<save>");
            lower.replace(begin, end - begin, "<save>");
            found = lower.find(suffix, begin + xr_strlen("<save>"));
        }
    }
}

void sanitize_line(xr_string& line, bool redactSecrets)
{
    xr_string lower = line;
    std::ranges::transform(lower, lower.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });

    if (const size_t command = lower.find("command line"); command != xr_string::npos)
    {
        const size_t separator = line.find(':', command);
        line.replace(separator == xr_string::npos ? command : separator + 1, xr_string::npos, " <redacted>");
        return;
    }

    if (redactSecrets)
    {
        constexpr std::array sensitive{
            "password", "passwd", "token", "secret", "authorization", "auth_key",
            "login", "email", "player_name", "account_name"};
        for (const std::string_view key : sensitive)
        {
            const size_t position = lower.find(key);
            if (position == xr_string::npos)
                continue;
            size_t separator = line.find('=', position + key.size());
            if (separator == xr_string::npos)
                separator = line.find_first_of(" \t", position + key.size());
            if (separator != xr_string::npos)
                line.replace(separator + 1, xr_string::npos, " <redacted>");
            break;
        }
    }

    redact_save_names(line);
    redact_network_tokens(line);
}
} // namespace

xr_string utf8_of(const std::filesystem::path& name)
{
    const std::u8string text = name.u8string();
    return {reinterpret_cast<const char*>(text.data()), text.size()};
}

xr_string utf8_of_ansi(const std::string_view text)
{
    return xr_string(std::string_view(Platform::Narrow(Platform::WidenAnsi(text))));
}

void append(xr_string& text, const pcstr format, ...)
{
    va_list args, again;
    va_start(args, format);
    va_copy(again, args);
    const int length = std::vsnprintf(nullptr, 0, format, args);
    va_end(args);
    if (length > 0)
    {
        const size_t at = text.size();
        text.resize(at + length + 1);
        std::vsnprintf(text.data() + at, length + 1, format, again);
        text.pop_back();
    }
    va_end(again);
}

xr_string utc_now(const bool parted)
{
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    const auto midnight = std::chrono::floor<std::chrono::days>(now);
    const std::chrono::year_month_day date(midnight);
    const std::chrono::hh_mm_ss time(now - midnight);
    string64 text;
    xr_sprintf(text, parted ? "%04d-%02u-%02uT%02d:%02d:%02dZ" : "%04d%02u%02uT%02d%02d%02dZ", static_cast<int>(date.year()),
        static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()), static_cast<int>(time.hours().count()),
        static_cast<int>(time.minutes().count()), static_cast<int>(time.seconds().count()));
    return text;
}

Sanitizer::Sanitizer(const Places& places)
{
    const auto add = [this](const std::string_view value, const pcstr marker)
    {
        if (value.size() >= 3)
            m_replacements.push_back({xr_string(value), marker});
    };

    // The engine writes a name into its files' without the letters a file's name cannot have.
    const auto add_name = [&add](std::string name, const pcstr marker)
    {
        add(name, marker);
        const std::string whole = name;
        for (char& letter : name)
            if (strchr("\\/,.", letter))
                letter = '_';
        if (name != whole)
            add(name, marker);
    };
    add_name(Platform::user_name(), "<user>");
    add_name(Platform::computer_name(), "<machine>");

    // Drivers and libraries write a folder in their own way: whole in UTF-8, with the slashes of the disk.
    const auto add_folder = [&add](const std::string_view name, const std::filesystem::path& folder, const pcstr marker)
    {
        add(name, marker);
        const std::u8string whole = folder.generic_u8string();
        add({reinterpret_cast<const char*>(whole.data()), whole.size()}, marker);
    };
    const std::filesystem::path home = home_folder();
    add_folder(Platform::engine_name(home), home, "<user-profile>");
    add_folder(places.working_folder, Platform::native_path(places.working_folder), "<game-root>");
    add_folder(places.app_data, Platform::native_path(places.app_data), "<app-data>");
    add_folder(places.game_data, Platform::native_path(places.game_data), "<game-data>");

    std::ranges::stable_sort(m_replacements, std::ranges::greater{}, [](const Replacement& it) { return it.value.size(); });
}

xr_string Sanitizer::apply(const std::string_view text, const bool secrets) const
{
    xr_string source(text);
    for (const Replacement& replacement : m_replacements)
        replace_case_insensitive(source, replacement.value, replacement.marker);

    xr_string result;
    result.reserve(source.size());
    for (size_t offset = 0; offset < source.size();)
    {
        const size_t end = source.find('\n', offset);
        xr_string line = source.substr(offset, end == xr_string::npos ? end : end - offset);
        sanitize_line(line, secrets);
        result += line;
        if (end == xr_string::npos)
            break;
        result += '\n';
        offset = end + 1;
    }
    return utf8_of_ansi(result);
}
} // namespace Report
