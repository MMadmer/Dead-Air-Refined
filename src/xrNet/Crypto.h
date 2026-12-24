// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// What is asked of the system's cryptography besides hashes: CNG on Windows, OpenSSL elsewhere.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace Net
{
// Whether `signature` (r, then s) is of the message's SHA-256 by the P-256 key whose point is `key` (x, then y).
bool VerifyP256(std::span<const std::uint8_t, 64> key, std::string_view message, std::span<const std::uint8_t, 64> signature);

// Opens what AES-256 sealed in Galois/counter mode; `header` was sealed as it is. False, and no text, when one bit differs.
bool OpenAes256Gcm(std::span<const std::uint8_t, 32> key, std::span<const std::uint8_t, 12> nonce,
    std::span<const std::uint8_t, 16> tag, std::span<const std::uint8_t> header, std::span<const std::uint8_t> sealed,
    std::string& text);

bool RandomBytes(std::span<std::uint8_t> bytes);
// Zeroes what was a secret, though nobody reads it again.
void Wipe(std::span<std::uint8_t> secret);
} // namespace Net
