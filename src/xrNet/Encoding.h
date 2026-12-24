// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Bytes written as text: hexadecimal, base64url (RFC 4648 section 5, no padding) and the values of a form.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Net
{
std::string Hex(std::span<const std::uint8_t> bytes); // lower case

std::string EncodeBase64Url(std::span<const std::uint8_t> bytes);
// Padding is accepted; anything else outside the alphabet, or bits left over that are not zero, is refused.
bool DecodeBase64Url(std::string_view text, std::vector<std::uint8_t>& bytes);

// A value of application/x-www-form-urlencoded.
std::string EncodeForm(std::string_view text);
} // namespace Net
