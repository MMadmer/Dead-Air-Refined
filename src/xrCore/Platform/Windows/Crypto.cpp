// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Crypto.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cstring>

namespace Platform
{
bool sha256(std::span<const u8> data, u8 (&digest)[32])
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0)))
        return false;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0));
    while (ok && !data.empty())
    {
        const std::span<const u8> piece = data.first(std::min<size_t>(data.size(), 1u << 30));
        ok = BCRYPT_SUCCESS(BCryptHashData(hash, const_cast<PUCHAR>(piece.data()), static_cast<ULONG>(piece.size()), 0));
        data = data.subspan(piece.size());
    }
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
    if (hash)
        BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return ok;
}

bool verify_p256(const u8 (&key)[64], const u8 (&digest)[32], const u8 (&signature)[64])
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0)))
        return false;
    struct
    {
        BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};
        u8 point[64];
    } blob;
    std::memcpy(blob.point, key, sizeof(key));
    BCRYPT_KEY_HANDLE handle = nullptr;
    bool ok = BCRYPT_SUCCESS(BCryptImportKeyPair(
        algorithm, nullptr, BCRYPT_ECCPUBLIC_BLOB, &handle, reinterpret_cast<PUCHAR>(&blob), sizeof(blob), 0));
    if (ok)
    {
        ok = BCRYPT_SUCCESS(BCryptVerifySignature(
            handle, nullptr, const_cast<PUCHAR>(digest), sizeof(digest), const_cast<PUCHAR>(signature), sizeof(signature), 0));
        BCryptDestroyKey(handle);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return ok;
}
} // namespace Platform
