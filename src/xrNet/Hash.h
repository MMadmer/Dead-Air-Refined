// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// SHA-256, for everything that has to answer "are these the bytes that were promised?".

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stop_token>
#include <string>
#include <utility>

namespace Net
{
using Digest = std::array<std::uint8_t, 32>;

// A digest of bytes that come in pieces. A copy goes on from where its original stands.
class Sha256
{
public:
    Sha256();
    Sha256(const Sha256& other);
    Sha256(Sha256&& other) noexcept : m_state(std::exchange(other.m_state, nullptr)) {}
    Sha256& operator=(Sha256 other) noexcept
    {
        std::swap(m_state, other.m_state);
        return *this;
    }
    ~Sha256();

    void Append(const void* data, std::size_t size);
    // The digest of what was appended; the object is spent. False when the system's provider failed on the way.
    bool Finish(Digest& digest);
    // The same as text, empty on a failure.
    std::string Finish();

private:
    void* m_state{}; // the provider's, or null after a failure
};

bool Hash(const void* data, std::size_t size, Digest& digest);

// The digests below are 64 lower-case hexadecimal digits, or empty: a failure equals no digest that was promised.
std::string HashText(const void* data, std::size_t size);

// Of a file. Missing, unreadable and cancelled are failures alike.
std::string HashFile(const std::filesystem::path& path, const std::stop_token& cancel = {});
// Of its first `bytes` bytes, all of which have to be there: what an interrupted download left is a beginning of the asset.
std::string HashFilePrefix(const std::filesystem::path& path, std::uint64_t bytes, const std::stop_token& cancel = {});
} // namespace Net
