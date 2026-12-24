// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Encoding.h"

std::string Net::Hex(std::span<const std::uint8_t> bytes)
{
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const std::uint8_t byte : bytes)
    {
        out += digits[byte >> 4];
        out += digits[byte & 15];
    }
    return out;
}

std::string Net::EncodeBase64Url(std::span<const std::uint8_t> bytes)
{
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    out.reserve((bytes.size() * 4 + 2) / 3);
    std::uint32_t held = 0;
    unsigned bits = 0;
    for (const std::uint8_t byte : bytes)
    {
        held = (held << 8) | byte;
        for (bits += 8; bits >= 6;)
            out += alphabet[(held >> (bits -= 6)) & 63];
    }
    if (bits)
        out += alphabet[(held << (6 - bits)) & 63];
    return out;
}

bool Net::DecodeBase64Url(std::string_view text, std::vector<std::uint8_t>& bytes)
{
    bytes.clear();
    while (text.ends_with('='))
        text.remove_suffix(1);
    std::uint32_t held = 0;
    unsigned bits = 0;
    for (const char c : text)
    {
        std::uint32_t value;
        if (c >= 'A' && c <= 'Z')
            value = c - 'A';
        else if (c >= 'a' && c <= 'z')
            value = c - 'a' + 26;
        else if (c >= '0' && c <= '9')
            value = c - '0' + 52;
        else if (c == '-')
            value = 62;
        else if (c == '_')
            value = 63;
        else
            return false;
        held = (held << 6) | value;
        bits += 6;
        if (bits >= 8)
            bytes.push_back(static_cast<std::uint8_t>(held >> (bits -= 8)));
    }
    return bits < 6 && !(held & ((1u << bits) - 1));
}

std::string Net::EncodeForm(std::string_view text)
{
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(text.size() * 3);
    for (const char c : text)
    {
        const auto byte = static_cast<std::uint8_t>(c);
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
            c == '~')
            out += c;
        else
            (out += '%') += {digits[byte >> 4], digits[byte & 15]};
    }
    return out;
}
