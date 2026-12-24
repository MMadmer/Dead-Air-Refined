// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Unpacks a raw deflate stream, the way a ZIP record holds it, fed in pieces.

#include <zlib.h>

#include <cstdint>
#include <vector>

class Inflater
{
public:
    Inflater() { m_ready = inflateInit2(&m_stream, -MAX_WBITS) == Z_OK; }
    ~Inflater() { inflateEnd(&m_stream); }
    Inflater(const Inflater&) = delete;
    Inflater& operator=(const Inflater&) = delete;

    template <class Sink>
    bool Feed(const std::uint8_t* data, std::size_t size, const Sink& sink)
    {
        if (!m_ready || m_ended)
            return m_ready && !size;
        m_stream.next_in = const_cast<Bytef*>(data);
        m_stream.avail_in = static_cast<uInt>(size);
        do
        {
            m_stream.next_out = m_buffer.data();
            m_stream.avail_out = static_cast<uInt>(m_buffer.size());
            const int result = inflate(&m_stream, Z_NO_FLUSH);
            // Nothing more can come out before more goes in, which is not damage.
            if (result == Z_BUF_ERROR && !m_stream.avail_in)
                break;
            if ((result != Z_OK && result != Z_STREAM_END) || !sink(m_buffer.data(), m_buffer.size() - m_stream.avail_out))
                return false;
            m_ended = result == Z_STREAM_END;
        } while (!m_ended && (m_stream.avail_in || !m_stream.avail_out));
        return !m_stream.avail_in;
    }

    bool Ended() const { return m_ended; }

private:
    z_stream m_stream{};
    std::vector<std::uint8_t> m_buffer = std::vector<std::uint8_t>(256 * 1024);
    bool m_ready{};
    bool m_ended{};
};
