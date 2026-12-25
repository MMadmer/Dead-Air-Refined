// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The bytes of a save's own files and records: numbers with the least byte first, one after another without a gap.
#pragma once

#include "xrCore/xr_types.h"
#include "xrCommon/xr_vector.h"

#include <array>
#include <bit>
#include <cstring>
#include <span>
#include <type_traits>

namespace SaveBytes
{
template <typename T>
concept Number = std::is_arithmetic_v<T> && !std::is_same_v<T, bool>;

static_assert(std::endian::native == std::endian::little);

// Zero when it does not stand whole within the bytes.
template <Number T>
[[nodiscard]] T number_at(const std::span<const u8> bytes, const size_t offset)
{
    T value{};
    if (offset <= bytes.size() && sizeof(T) <= bytes.size() - offset)
        std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return value;
}

class Writer
{
    xr_vector<u8>& m_bytes;

public:
    explicit Writer(xr_vector<u8>& bytes) : m_bytes(bytes) {}

    template <Number T>
    void write(const T value)
    {
        const auto bytes = std::bit_cast<std::array<u8, sizeof(T)>>(value);
        m_bytes.insert(m_bytes.end(), bytes.begin(), bytes.end());
    }
    void write(const std::span<const u8> bytes) { m_bytes.insert(m_bytes.end(), bytes.begin(), bytes.end()); }

    // In the place of a number written before.
    template <Number T>
    void write_at(const size_t offset, const T value)
    {
        VERIFY(offset <= m_bytes.size() && sizeof(T) <= m_bytes.size() - offset);
        std::memcpy(m_bytes.data() + offset, &value, sizeof(T));
    }
};

// Reads inside its bytes alone: past their end every value is zero and good() is false from then on.
class Reader
{
    std::span<const u8> m_left;
    bool m_good{true};

public:
    explicit Reader(const std::span<const u8> bytes) : m_left(bytes) {}

    [[nodiscard]] bool good() const { return m_good; }
    [[nodiscard]] bool finished() const { return m_left.empty(); }
    [[nodiscard]] size_t left() const { return m_left.size(); }

    std::span<const u8> bytes(const size_t size)
    {
        if (!m_good || size > m_left.size())
        {
            m_good = false;
            return {};
        }
        const std::span<const u8> result = m_left.first(size);
        m_left = m_left.subspan(size);
        return result;
    }

    template <Number T>
    T read()
    {
        return number_at<T>(bytes(sizeof(T)), 0);
    }
    // One after another, each of its own size.
    template <Number First, Number... Rest>
    void read(First& first, Rest&... rest)
    {
        first = read<First>();
        ((rest = read<Rest>()), ...);
    }
};
} // namespace SaveBytes
