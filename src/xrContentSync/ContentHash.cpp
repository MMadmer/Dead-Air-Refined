// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "ContentHash.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#include <share.h>

#pragma comment(lib, "bcrypt.lib")
#else
#include <openssl/evp.h>
#endif

namespace
{
// One read size for everything. Large enough that a 300 MB bundle is a few hundred syscalls,
// small enough that a cancelled hash notices within a few milliseconds.
constexpr std::size_t ReadChunk = 1024 * 1024;

// Hashes `limit` bytes of the file, or the whole file when `limit` is absent. Returns empty on
// any failure, including a file shorter than `limit` - a short file is not a prefix.
std::string hash_file(const std::filesystem::path& path, const std::uint64_t* limit, const std::atomic_bool& cancel)
{
#ifdef _WIN32
    std::FILE* const file = _wfsopen(path.c_str(), L"rbSN", _SH_DENYWR); // S: read from the first byte to the last
#else
    std::FILE* const file = std::fopen(path.c_str(), "rbe");
#endif
    if (!file)
        return {};
    std::setvbuf(file, nullptr, _IONBF, 0);

    ContentHash::Stream digest;
    bool success = digest.Open();
    std::uint64_t remaining = limit ? *limit : 0;
    std::vector<unsigned char> buffer(ReadChunk);
    while (success && (!limit || remaining))
    {
        const std::size_t want = limit ? static_cast<std::size_t>(std::min<std::uint64_t>(remaining, ReadChunk)) : ReadChunk;
        const std::size_t read = cancel.load(std::memory_order_acquire) ? 0 : std::fread(buffer.data(), 1, want, file);
        success = digest.Append(buffer.data(), read);
        remaining -= limit ? read : 0;
        if (read == want)
            continue;
        // End of file. With a limit still outstanding the file is shorter than the caller believes, which is a failure
        // rather than a short answer.
        success = success && !limit && std::feof(file) && !cancel.load(std::memory_order_acquire);
        break;
    }
    std::fclose(file);
    return success ? digest.Finish() : std::string{};
}
}

namespace ContentHash
{
#ifdef _WIN32
struct Stream::Impl
{
    ~Impl()
    {
        if (hash)
            BCryptDestroyHash(hash);
        if (algorithm)
            BCryptCloseAlgorithmProvider(algorithm, 0);
    }

    bool open()
    {
        DWORD objectLength = 0, written = 0;
        if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
            BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength), &written, 0) < 0)
            return false;
        object.resize(objectLength);
        return BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0) >= 0;
    }
    bool append(const unsigned char* data, std::size_t size)
    {
        // The system counts in a DWORD: more than it holds would be cut to a wrong digest that looks like one.
        while (size)
        {
            const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(size, 64u * 1024 * 1024));
            if (BCryptHashData(hash, const_cast<PUCHAR>(data), chunk, 0) < 0)
                return false;
            data += chunk;
            size -= chunk;
        }
        return true;
    }
    bool finish(unsigned char (&digest)[32]) { return BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0; }

    BCRYPT_ALG_HANDLE algorithm{};
    BCRYPT_HASH_HANDLE hash{};
    std::vector<unsigned char> object;
};
#else
struct Stream::Impl
{
    ~Impl() { EVP_MD_CTX_free(hash); }

    bool open()
    {
        hash = EVP_MD_CTX_new();
        return hash && EVP_DigestInit_ex(hash, EVP_sha256(), nullptr);
    }
    bool append(const unsigned char* data, const std::size_t size) { return EVP_DigestUpdate(hash, data, size); }
    bool finish(unsigned char (&digest)[32]) { return EVP_DigestFinal_ex(hash, digest, nullptr); }

    EVP_MD_CTX* hash{};
};
#endif

Stream::Stream() : m_impl(std::make_unique<Impl>()) {}
Stream::~Stream() = default;
Stream::Stream(Stream&&) noexcept = default;
Stream& Stream::operator=(Stream&&) noexcept = default;

bool Stream::Open() { return m_impl && m_impl->open(); }

bool Stream::Append(const void* data, std::size_t size)
{
    return m_impl && m_impl->hash && m_impl->append(static_cast<const unsigned char*>(data), size);
}

std::string Stream::Finish()
{
    unsigned char digest[32];
    if (!m_impl || !m_impl->hash || !m_impl->finish(digest))
        return {};

    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(sizeof(digest) * 2);
    for (const unsigned char byte : digest)
    {
        result.push_back(hex[byte >> 4]);
        result.push_back(hex[byte & 0x0f]);
    }
    return result;
}

std::string File(const std::filesystem::path& path, const std::atomic_bool& cancel)
{
    return hash_file(path, nullptr, cancel);
}

std::string FilePrefix(const std::filesystem::path& path, std::uint64_t bytes, const std::atomic_bool& cancel)
{
    return hash_file(path, &bytes, cancel);
}

std::string Buffer(const void* data, std::size_t size)
{
    Stream digest;
    if (!digest.Open() || !digest.Append(data, size))
        return {};
    return digest.Finish();
}
}
