// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "xrServices/KeyStore.h"

#include "xrCore/Platform/System.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <openssl/core_names.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/pem.h>

// A file for each name that the user alone may read, in the folder the system gives a program for its data.
namespace
{
namespace fs = std::filesystem;

template <auto Free>
struct Freed
{
    void operator()(auto* object) const { Free(object); }
};
using File = std::unique_ptr<std::FILE, Freed<std::fclose>>;
using Key = std::unique_ptr<EVP_PKEY, Freed<EVP_PKEY_free>>;
using KeyContext = std::unique_ptr<EVP_PKEY_CTX, Freed<EVP_PKEY_CTX_free>>;
using Signature = std::unique_ptr<ECDSA_SIG, Freed<ECDSA_SIG_free>>;

// Empty without a home.
fs::path kept(const pcstr name)
{
    fs::path folder = Platform::variable("XDG_DATA_HOME");
    if (!folder.is_absolute())
    {
        const std::string home = Platform::variable("HOME");
        if (home.empty())
            return {};
        folder = fs::path(home) / ".local/share";
    }
    folder /= "dead-air-refined/keys";
    std::error_code failure;
    fs::create_directories(folder, failure);
    fs::permissions(folder, fs::perms::owner_all, failure);
    return failure ? fs::path() : folder / name;
}

// Whole or not at all: what was kept before stays until the new one is written.
template <typename Write>
bool keep(const fs::path& path, Write&& write)
{
    if (path.empty())
        return false;
    fs::path fresh = path;
    fresh += ".new";
    ::unlink(fresh.c_str());
    const int descriptor = ::open(fresh.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
    File file(descriptor < 0 ? nullptr : ::fdopen(descriptor, "wb"));
    if (!file)
        return false;
    const bool written = write(file.get()) && std::fflush(file.get()) == 0 && ::fsync(descriptor) == 0;
    file.reset();
    if (written && ::rename(fresh.c_str(), path.c_str()) == 0)
        return true;
    ::unlink(fresh.c_str());
    return false;
}

EVP_PKEY* key_of(const u64 key) { return reinterpret_cast<EVP_PKEY*>(key); }
} // namespace

std::string KeyStore::Read(const pcstr name)
{
    std::ifstream file(kept(name), std::ios::binary);
    return {std::istreambuf_iterator(file), {}};
}

bool KeyStore::Keep(const pcstr name, const std::string_view secret)
{
    return keep(kept(name), [secret](std::FILE* file) {
        return std::fwrite(secret.data(), 1, secret.size(), file) == secret.size();
    });
}

void KeyStore::Forget(const pcstr name)
{
    std::error_code failure;
    fs::remove(kept(name), failure);
}

KeyStore::SigningKey::~SigningKey() { EVP_PKEY_free(key_of(m_key)); }

KeyStore::SigningKey::Opened KeyStore::SigningKey::Open(const pcstr name)
{
    const fs::path path = kept(name);
    if (path.empty())
        return Opened::NoStore;
    Key key;
    if (const File file{std::fopen(path.c_str(), "rb")})
        key.reset(PEM_read_PrivateKey(file.get(), nullptr, nullptr, nullptr));
    if (!key)
    {
        key.reset(EVP_EC_gen("P-256"));
        const auto write = [&key](std::FILE* file) {
            return PEM_write_PKCS8PrivateKey(file, key.get(), nullptr, nullptr, 0, nullptr, nullptr) == 1;
        };
        if (!key || !keep(path, write))
            return Opened::NoKey;
    }
    EVP_PKEY_free(key_of(m_key));
    m_key = reinterpret_cast<u64>(key.release());
    return Opened::Yes;
}

bool KeyStore::SigningKey::Public(const std::span<u8, 64> point) const
{
    // (Its first byte says that both halves are written.)
    std::array<u8, 65> octets;
    size_t size = 0;
    if (EVP_PKEY_get_octet_string_param(key_of(m_key), OSSL_PKEY_PARAM_PUB_KEY, octets.data(), octets.size(), &size) != 1 ||
        size != octets.size() || octets[0] != POINT_CONVERSION_UNCOMPRESSED)
        return false;
    std::ranges::copy(std::span(octets).subspan<1>(), point.begin());
    return true;
}

bool KeyStore::SigningKey::Sign(const std::span<const u8, 32> digest, const std::span<u8, 64> signature) const
{
    const KeyContext context(EVP_PKEY_CTX_new_from_pkey(nullptr, key_of(m_key), nullptr));
    std::array<u8, 80> sealed; // the longest one of this curve is 72 bytes
    size_t size = sealed.size();
    if (!context || EVP_PKEY_sign_init(context.get()) != 1 ||
        EVP_PKEY_sign(context.get(), sealed.data(), &size, digest.data(), digest.size()) != 1)
        return false;
    const u8* at = sealed.data();
    const Signature numbers(d2i_ECDSA_SIG(nullptr, &at, static_cast<long>(size)));
    return numbers && BN_bn2binpad(ECDSA_SIG_get0_r(numbers.get()), signature.data(), 32) == 32 &&
        BN_bn2binpad(ECDSA_SIG_get0_s(numbers.get()), signature.data() + 32, 32) == 32;
}
