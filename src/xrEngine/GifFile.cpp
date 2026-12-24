// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "GifFile.h"
#include "VideoTexels.h"

#include <algorithm>

namespace
{
constexpr u32 LONGEST_CODE = 12;
constexpr u32 CODES = 1 << LONGEST_CODE;

struct Bytes
{
    std::span<const u8> all;
    size_t at{};

    [[nodiscard]] bool has(const size_t count) const { return count <= all.size() - at; }
    u8 byte() { return has(1) ? all[at++] : 0; }
    u32 word()
    {
        const u32 low = byte();
        return low | u32(byte()) << 8;
    }
    std::span<const u8> take(const size_t count)
    {
        const auto taken = has(count) ? all.subspan(at, count) : std::span<const u8>();
        at = std::min(at + count, all.size());
        return taken;
    }
    // Blocks of up to 255 bytes, a length before each and an empty one at the end.
    void skip_blocks()
    {
        while (const u8 size = byte())
            take(size);
    }
};

// The table of colours the flags speak of: 2, 4... 256 of them.
size_t palette_size(const u8 flags) { return flags & 0x80 ? size_t(3) << ((flags & 7) + 1) : 0; }

// The indices of a frame's pixels, one after another; returns how many the file has.
size_t unpack(Bytes from, const u8 code_size, const std::span<u8> to)
{
    static thread_local u16 before[CODES];
    static thread_local u8 last[CODES], stack[CODES + 1];

    const u32 clear = 1u << code_size, end = clear + 1;
    for (u32 code = 0; code < clear; ++code)
        last[code] = u8(code);

    u32 width = code_size + 1, next = end + 1, previous = CODES;
    u8 first = 0;
    u32 bits = 0, held = 0;
    size_t written = 0, left = 0;
    while (written < to.size())
    {
        while (held < width)
        {
            if (!left && !(left = from.byte()))
                return written;
            --left;
            bits |= u32(from.byte()) << held;
            held += 8;
        }
        u32 code = bits & ((1u << width) - 1);
        bits >>= width;
        held -= width;

        if (code == end)
            break;
        if (code == clear)
        {
            width = code_size + 1;
            next = end + 1;
            previous = CODES;
            continue;
        }
        if (previous == CODES)
        {
            if (code >= clear)
                break;
            to[written++] = first = u8(code);
            previous = code;
            continue;
        }
        if (code > next)
            break;

        // A string is its last pixel after the string of another code; one that is not there yet is the previous one and
        // its first pixel again.
        const u32 said = code;
        u32 depth = 0;
        if (code == next)
        {
            stack[depth++] = first;
            code = previous;
        }
        for (; code > clear; code = before[code])
            stack[depth++] = last[code];
        stack[depth++] = first = last[code];
        if (next < CODES)
        {
            before[next] = u16(previous);
            last[next] = first;
            if (++next == 1u << width && width < LONGEST_CODE)
                ++width;
        }
        previous = said;
        while (depth && written < to.size())
            to[written++] = stack[--depth];
    }
    return written;
}
} // namespace

bool GifFile::Open(const std::span<const u8> bytes)
{
    m_bytes = bytes;
    m_frames.clear();
    Bytes file{bytes};
    const auto sign = file.take(6);
    if (sign.empty() || std::memcmp(sign.data(), "GIF8", 4) != 0)
        return false;
    m_width = file.word();
    m_height = file.word();
    const u8 flags = file.byte();
    file.take(2);
    const auto palette = file.take(palette_size(flags));

    // What comes before a frame speaks of it.
    Frame next{};
    next.transparent = -1;
    while (file.has(1))
    {
        const u8 kind = file.byte();
        if (kind == 0x21)
        {
            if (file.byte() == 0xF9 && file.has(5) && file.all[file.at] == 4)
            {
                file.byte();
                const u8 said = file.byte();
                next.disposal = Disposal(std::min((said >> 2) & 7, 3));
                next.delay = file.word() * 10;
                const u8 index = file.byte();
                next.transparent = said & 1 ? s16(index) : s16(-1);
            }
            file.skip_blocks();
            continue;
        }
        if (kind != 0x2C || !file.has(10))
            break;
        next.left = file.word();
        next.top = file.word();
        next.width = file.word();
        next.height = file.word();
        const u8 said = file.byte();
        next.interlaced = said & 0x40;
        const auto own = file.take(palette_size(said));
        next.palette = own.empty() ? palette : own;
        next.code_size = file.byte();
        next.data = file.at;
        if (next.width > VideoTexels::LARGEST || next.height > VideoTexels::LARGEST)
            return false;
        file.skip_blocks();
        if (next.width && next.height && next.code_size >= 1 && next.code_size <= 8)
            m_frames.push_back(next);
        next = {};
        next.transparent = -1;
    }

    // A file may state no screen at all.
    if (!m_width || !m_height)
    {
        for (const Frame& frame : m_frames)
        {
            m_width = std::max(m_width, frame.left + frame.width);
            m_height = std::max(m_height, frame.top + frame.height);
        }
    }
    return !m_frames.empty() && m_width <= VideoTexels::LARGEST && m_height <= VideoTexels::LARGEST;
}

void GifFile::Draw(const Frame& frame, const std::span<u32> screen)
{
    m_indices.resize(size_t(frame.width) * frame.height);
    const size_t count = unpack({m_bytes, frame.data}, frame.code_size, m_indices);

    u32 row = 0, pass = 0;
    constexpr struct
    {
        u32 first, step;
    } passes[] = {{0, 8}, {4, 8}, {2, 4}, {1, 2}};
    for (size_t at = 0; at < count; at += frame.width)
    {
        const u32 y = frame.top + row;
        if (y < m_height)
        {
            u32* const line = screen.data() + size_t(y) * m_width;
            const u32 seen = std::min<u32>(frame.width, m_width > frame.left ? m_width - frame.left : 0);
            for (u32 x = 0; x < seen && at + x < count; ++x)
            {
                const u8 index = m_indices[at + x];
                if (index == frame.transparent || size_t(index) * 3 + 3 > frame.palette.size())
                    continue;
                const u8* const colour = frame.palette.data() + size_t(index) * 3;
                line[frame.left + x] = 0xff000000u | u32(colour[2]) << 16 | u32(colour[1]) << 8 | colour[0];
            }
        }
        if (!frame.interlaced)
        {
            ++row;
            continue;
        }
        row += passes[pass].step;
        while (row >= frame.height && pass + 1 < std::size(passes))
            row = passes[++pass].first;
    }
}
