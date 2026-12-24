// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/Crypto.h"

#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/param_build.h>
#include <openssl/ecdsa.h>

#include <algorithm>
#include <memory>

namespace Platform
{
namespace
{
template <auto Free>
struct Freed
{
    void operator()(auto* object) const { Free(object); }
};
template <typename Object, auto Free>
using Owned = std::unique_ptr<Object, Freed<Free>>;

// The public key of a point.
Owned<EVP_PKEY, EVP_PKEY_free> public_key(const u8 (&key)[64])
{
    u8 point[65]{4}; // both coordinates, as they are
    std::copy(std::begin(key), std::end(key), point + 1);
    OSSL_PARAM said[] = {
        OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, const_cast<char*>("prime256v1"), 0),
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, point, sizeof(point)),
        OSSL_PARAM_construct_end(),
    };
    const Owned<EVP_PKEY_CTX, EVP_PKEY_CTX_free> context(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr));
    EVP_PKEY* made = nullptr;
    if (!context || EVP_PKEY_fromdata_init(context.get()) != 1 || EVP_PKEY_fromdata(context.get(), &made, EVP_PKEY_PUBLIC_KEY, said) != 1)
        return {};
    return Owned<EVP_PKEY, EVP_PKEY_free>(made);
}
} // namespace

bool sha256(const std::span<const u8> data, u8 (&digest)[32])
{
    return EVP_Digest(data.data(), data.size(), digest, nullptr, EVP_sha256(), nullptr) == 1;
}

bool verify_p256(const u8 (&key)[64], const u8 (&digest)[32], const u8 (&signature)[64])
{
    const Owned<ECDSA_SIG, ECDSA_SIG_free> pair(ECDSA_SIG_new());
    BIGNUM *r = BN_bin2bn(signature, 32, nullptr), *s = BN_bin2bn(signature + 32, 32, nullptr);
    if (!pair || !r || !s || ECDSA_SIG_set0(pair.get(), r, s) != 1)
    {
        BN_free(r);
        BN_free(s);
        return false;
    }
    u8 encoded[80];
    u8* end = encoded;
    const int size = i2d_ECDSA_SIG(pair.get(), nullptr);
    if (size <= 0 || size > static_cast<int>(sizeof(encoded)) || i2d_ECDSA_SIG(pair.get(), &end) != size)
        return false;

    const Owned<EVP_PKEY, EVP_PKEY_free> owner = public_key(key);
    const Owned<EVP_PKEY_CTX, EVP_PKEY_CTX_free> context(owner ? EVP_PKEY_CTX_new_from_pkey(nullptr, owner.get(), nullptr) : nullptr);
    return context && EVP_PKEY_verify_init(context.get()) == 1 &&
        EVP_PKEY_verify(context.get(), encoded, static_cast<size_t>(size), digest, sizeof(digest)) == 1;
}
} // namespace Platform
