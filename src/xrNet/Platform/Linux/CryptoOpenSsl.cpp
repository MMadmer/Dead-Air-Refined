// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrNet/Crypto.h"
#include "xrNet/Hash.h"

#include <algorithm>
#include <memory>

#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/params.h>
#include <openssl/rand.h>

namespace
{
template <auto Free>
struct Freed
{
    void operator()(auto* object) const { Free(object); }
};
using Key = std::unique_ptr<EVP_PKEY, Freed<EVP_PKEY_free>>;
using KeyContext = std::unique_ptr<EVP_PKEY_CTX, Freed<EVP_PKEY_CTX_free>>;
using CipherContext = std::unique_ptr<EVP_CIPHER_CTX, Freed<EVP_CIPHER_CTX_free>>;
using Signature = std::unique_ptr<ECDSA_SIG, Freed<ECDSA_SIG_free>>;

Key public_key(std::span<const std::uint8_t, 64> point)
{
    std::array<std::uint8_t, 65> octets{4}; // both halves of the point are written
    std::ranges::copy(point, octets.begin() + 1);
    char group[] = "prime256v1";
    OSSL_PARAM parameters[] = {OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, group, 0),
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, octets.data(), octets.size()), OSSL_PARAM_construct_end()};
    const KeyContext context(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr));
    EVP_PKEY* key{};
    if (!context || EVP_PKEY_fromdata_init(context.get()) <= 0 ||
        EVP_PKEY_fromdata(context.get(), &key, EVP_PKEY_PUBLIC_KEY, parameters) <= 0)
        return {};
    return Key(key);
}
} // namespace

Net::Sha256::Sha256()
{
    EVP_MD_CTX* const state = EVP_MD_CTX_new();
    m_state = state;
    if (state && EVP_DigestInit_ex2(state, EVP_sha256(), nullptr) != 1)
        EVP_MD_CTX_free(static_cast<EVP_MD_CTX*>(std::exchange(m_state, nullptr)));
}

Net::Sha256::Sha256(const Sha256& other)
{
    if (!other.m_state)
        return;
    EVP_MD_CTX* const state = EVP_MD_CTX_new();
    if (state && EVP_MD_CTX_copy_ex(state, static_cast<EVP_MD_CTX*>(other.m_state)) == 1)
        m_state = state;
    else
        EVP_MD_CTX_free(state);
}

Net::Sha256::~Sha256() { EVP_MD_CTX_free(static_cast<EVP_MD_CTX*>(m_state)); }

void Net::Sha256::Append(const void* data, std::size_t size)
{
    if (m_state && EVP_DigestUpdate(static_cast<EVP_MD_CTX*>(m_state), data, size) != 1)
        EVP_MD_CTX_free(static_cast<EVP_MD_CTX*>(std::exchange(m_state, nullptr)));
}

bool Net::Sha256::Finish(Digest& digest)
{
    return m_state && EVP_DigestFinal_ex(static_cast<EVP_MD_CTX*>(m_state), digest.data(), nullptr) == 1;
}

bool Net::VerifyP256(
    std::span<const std::uint8_t, 64> key, std::string_view message, std::span<const std::uint8_t, 64> signature)
{
    Digest digest;
    const Key point = public_key(key);
    const Signature pair(ECDSA_SIG_new());
    if (!point || !pair || !Hash(message.data(), message.size(), digest))
        return false;
    BIGNUM* const r = BN_bin2bn(signature.data(), 32, nullptr);
    BIGNUM* const s = BN_bin2bn(signature.data() + 32, 32, nullptr);
    if (!ECDSA_SIG_set0(pair.get(), r, s))
    {
        BN_free(r);
        BN_free(s);
        return false;
    }
    std::array<std::uint8_t, 80> written; // two integers of 33 bytes with their headers
    unsigned char* end = written.data();
    const int size = i2d_ECDSA_SIG(pair.get(), &end);
    const KeyContext context(EVP_PKEY_CTX_new_from_pkey(nullptr, point.get(), nullptr));
    return size > 0 && context && EVP_PKEY_verify_init(context.get()) > 0 &&
        EVP_PKEY_verify(context.get(), written.data(), static_cast<std::size_t>(size), digest.data(), digest.size()) == 1;
}

bool Net::OpenAes256Gcm(std::span<const std::uint8_t, 32> key, std::span<const std::uint8_t, 12> nonce,
    std::span<const std::uint8_t, 16> tag, std::span<const std::uint8_t> header, std::span<const std::uint8_t> sealed,
    std::string& text)
{
    text.resize(sealed.size());
    auto* const out = reinterpret_cast<unsigned char*>(text.data());
    const CipherContext context(EVP_CIPHER_CTX_new());
    int written = 0;
    int last = 0;
    const bool ok = context && EVP_DecryptInit_ex2(context.get(), EVP_aes_256_gcm(), key.data(), nonce.data(), nullptr) == 1 &&
        EVP_DecryptUpdate(context.get(), nullptr, &written, header.data(), static_cast<int>(header.size())) == 1 &&
        EVP_DecryptUpdate(context.get(), out, &written, sealed.data(), static_cast<int>(sealed.size())) == 1 &&
        EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_AEAD_SET_TAG, static_cast<int>(tag.size()),
            const_cast<std::uint8_t*>(tag.data())) == 1 &&
        EVP_DecryptFinal_ex(context.get(), out + written, &last) == 1;
    if (!ok)
        text.clear();
    return ok;
}

bool Net::RandomBytes(std::span<std::uint8_t> bytes)
{
    return RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) == 1;
}

void Net::Wipe(std::span<std::uint8_t> secret) { OPENSSL_cleanse(secret.data(), secret.size()); }
