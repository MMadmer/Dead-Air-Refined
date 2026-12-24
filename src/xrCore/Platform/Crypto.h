// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

#include <span>

// The hash and the signature that files from outside are checked by.
namespace Platform
{
[[nodiscard]] bool sha256(std::span<const u8> data, u8 (&digest)[32]);
// ECDSA over P-256: `key` is the point's x and y, `signature` its r and s, big-endian.
[[nodiscard]] bool verify_p256(const u8 (&key)[64], const u8 (&digest)[32], const u8 (&signature)[64]);
} // namespace Platform
