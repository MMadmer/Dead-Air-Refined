// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrNet/Crypto.h"
#include "xrNet/Hash.h"

#include <algorithm>

#include <windows.h>
#include <bcrypt.h>

#pragma comment(lib, "bcrypt.lib")

namespace
{
// The interface takes what it only reads as writable.
PUCHAR input(std::span<const std::uint8_t> bytes) { return const_cast<PUCHAR>(bytes.data()); }
} // namespace

Net::Sha256::Sha256()
{
    BCRYPT_HASH_HANDLE state{};
    if (BCRYPT_SUCCESS(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &state, nullptr, 0, nullptr, 0, 0)))
        m_state = state;
}

Net::Sha256::Sha256(const Sha256& other)
{
    BCRYPT_HASH_HANDLE state{};
    if (other.m_state && BCRYPT_SUCCESS(BCryptDuplicateHash(other.m_state, &state, nullptr, 0, 0)))
        m_state = state;
}

Net::Sha256::~Sha256()
{
    if (m_state)
        BCryptDestroyHash(m_state);
}

void Net::Sha256::Append(const void* data, std::size_t size)
{
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    while (m_state && size)
    {
        const auto piece = static_cast<ULONG>(std::min<std::size_t>(size, 1u << 30));
        if (!BCRYPT_SUCCESS(BCryptHashData(m_state, const_cast<PUCHAR>(bytes), piece, 0)))
            BCryptDestroyHash(std::exchange(m_state, nullptr));
        bytes += piece;
        size -= piece;
    }
}

bool Net::Sha256::Finish(Digest& digest)
{
    return m_state && BCRYPT_SUCCESS(BCryptFinishHash(m_state, digest.data(), static_cast<ULONG>(digest.size()), 0));
}

bool Net::VerifyP256(
    std::span<const std::uint8_t, 64> key, std::string_view message, std::span<const std::uint8_t, 64> signature)
{
    Digest digest;
    if (!Hash(message.data(), message.size(), digest))
        return false;
    struct
    {
        BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};
        std::uint8_t point[64];
    } blob;
    std::ranges::copy(key, blob.point);
    BCRYPT_KEY_HANDLE handle{};
    if (!BCRYPT_SUCCESS(BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB, &handle,
            reinterpret_cast<PUCHAR>(&blob), sizeof(blob), 0)))
        return false;
    const bool ok = BCRYPT_SUCCESS(BCryptVerifySignature(handle, nullptr, input(digest), static_cast<ULONG>(digest.size()),
        input(signature), static_cast<ULONG>(signature.size()), 0));
    BCryptDestroyKey(handle);
    return ok;
}

bool Net::OpenAes256Gcm(std::span<const std::uint8_t, 32> key, std::span<const std::uint8_t, 12> nonce,
    std::span<const std::uint8_t, 16> tag, std::span<const std::uint8_t> header, std::span<const std::uint8_t> sealed,
    std::string& text)
{
    text.clear();
    BCRYPT_KEY_HANDLE handle{};
    if (!BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(
            BCRYPT_AES_GCM_ALG_HANDLE, &handle, nullptr, 0, input(key), static_cast<ULONG>(key.size()), 0)))
        return false;
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = input(nonce);
    info.cbNonce = static_cast<ULONG>(nonce.size());
    info.pbAuthData = input(header);
    info.cbAuthData = static_cast<ULONG>(header.size());
    info.pbTag = input(tag);
    info.cbTag = static_cast<ULONG>(tag.size());

    text.resize(sealed.size());
    const auto size = static_cast<ULONG>(sealed.size());
    ULONG written = 0;
    const bool ok = BCRYPT_SUCCESS(BCryptDecrypt(handle, input(sealed), size, &info, nullptr, 0,
                        reinterpret_cast<PUCHAR>(text.data()), size, &written, 0)) &&
        written == size;
    BCryptDestroyKey(handle);
    if (!ok)
        text.clear();
    return ok;
}

bool Net::RandomBytes(std::span<std::uint8_t> bytes)
{
    return BCRYPT_SUCCESS(BCryptGenRandom(
        nullptr, bytes.data(), static_cast<ULONG>(bytes.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG));
}

void Net::Wipe(std::span<std::uint8_t> secret) { SecureZeroMemory(secret.data(), secret.size()); }
