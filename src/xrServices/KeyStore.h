// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <span>
#include <string>
#include <string_view>

// What the user's own system keeps for the game: secrets under a name, and a key that signs and never leaves the system.
namespace KeyStore
{
// Empty when there is none.
[[nodiscard]] std::string Read(pcstr name);
[[nodiscard]] bool Keep(pcstr name, std::string_view secret);
void Forget(pcstr name);

// An ECDSA P-256 key, made when it is asked for the first time.
class SigningKey
{
public:
    SigningKey() = default;
    ~SigningKey();
    SigningKey(const SigningKey&) = delete;
    SigningKey& operator=(const SigningKey&) = delete;

    enum class Opened { Yes, NoStore, NoKey };
    [[nodiscard]] Opened Open(pcstr name);
    // The point: x, then y.
    [[nodiscard]] bool Public(std::span<u8, 64> point) const;
    // r, then s.
    [[nodiscard]] bool Sign(std::span<const u8, 32> digest, std::span<u8, 64> signature) const;

private:
    u64 m_key{};
};
} // namespace KeyStore
