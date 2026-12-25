/* SPDX-License-Identifier: GPL-2.0-or-later

   This decoder is derived from LZO 2.10 src/lzo1x_d2.c,
   src/lzo1x_d.ch, and src/lzo1_d.ch.

   Copyright (C) 1996-2017 Markus Franz Xaver Johannes Oberhumer
   All Rights Reserved.

   Dead Air changes keep the LZO1X bitstream and safe-decoder error
   semantics. Far from both ends of the buffers decompress_fast copies whole
   registers, more than an instruction asks for; the ends, and all that is
   wrong with a stream, are left to the loop that checks every byte.
 */

#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <emmintrin.h>
#include <limits>

namespace xr_lzo
{
constexpr lzo_uint literalMemcpyThreshold = 32;
constexpr lzo_uint matchMemcpyThreshold = 8;

inline void copy_literal_run(unsigned char*& output, const unsigned char*& input, lzo_uint length)
{
    if (length >= literalMemcpyThreshold)
    {
        std::memcpy(output, input, length);
        output += length;
        input += length;
        return;
    }

    while (length >= sizeof(std::uint64_t))
    {
        std::uint64_t value;
        std::memcpy(&value, input, sizeof(value));
        std::memcpy(output, &value, sizeof(value));
        output += sizeof(value);
        input += sizeof(value);
        length -= sizeof(value);
    }

    if (length >= sizeof(std::uint32_t))
    {
        std::uint32_t value;
        std::memcpy(&value, input, sizeof(value));
        std::memcpy(output, &value, sizeof(value));
        output += sizeof(value);
        input += sizeof(value);
        length -= sizeof(value);
    }

    while (length--)
        *output++ = *input++;
}

inline void copy_match(unsigned char*& output, const unsigned char* match, lzo_uint length, lzo_uint offset)
{
    // memcpy is valid only when the whole match is non-overlapping.
    if (length >= matchMemcpyThreshold && offset >= length)
    {
        std::memcpy(output, match, length);
        output += length;
        return;
    }

    // Fixed-size chunks retain LZO's overlap semantics for short offsets.
    if (offset >= sizeof(std::uint64_t))
    {
        while (length >= sizeof(std::uint64_t))
        {
            std::uint64_t value;
            std::memcpy(&value, match, sizeof(value));
            std::memcpy(output, &value, sizeof(value));
            output += sizeof(value);
            match += sizeof(value);
            length -= sizeof(value);
        }
    }
    else if (offset >= sizeof(std::uint32_t))
    {
        while (length >= sizeof(std::uint32_t))
        {
            std::uint32_t value;
            std::memcpy(&value, match, sizeof(value));
            std::memcpy(output, &value, sizeof(value));
            output += sizeof(value);
            match += sizeof(value);
            length -= sizeof(value);
        }
    }

    while (length--)
        *output++ = *match++;
}

ICF std::uint64_t load_8(const unsigned char* from)
{
    std::uint64_t value;
    std::memcpy(&value, from, sizeof(value));
    return value;
}

// The copies of decompress_fast write up to 15 bytes past `length`, and read as many past it.
ICF void copy_wild(unsigned char* output, const unsigned char* input, lzo_uint length)
{
    lzo_uint done = 0;
    do
    {
        const __m128i bytes = _mm_loadu_si128(reinterpret_cast<const __m128i*>(input + done));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(output + done), bytes);
        done += sizeof(bytes);
    } while (done < length);
}

// A match that runs into itself: its `offset` bytes, fewer than 16, over and over. They are repeated in a register, as a
// load that spans two stores just made would wait for both.
inline void copy_repeated(unsigned char* output, lzo_uint length, lzo_uint offset)
{
    const auto first = [](std::uint64_t value, lzo_uint bytes) { return value & ((std::uint64_t(1) << bytes * 8) - 1); };
    const unsigned char* const match = output - offset;
    std::uint64_t low = load_8(match), high;
    lzo_uint step = offset; // as many whole repetitions as a register holds
    if (offset >= 8)
        high = first(load_8(match + 8), offset - 8) | low << (offset - 8) * 8;
    else
    {
        static constexpr std::uint64_t each[]{ 0, 0x0101010101010101, 0x0001000100010001, 0x0001000001000001, 0x0000000100000001,
            0x0000010000000001, 0x0001000000000001, 0x0100000000000001 };
        low = first(low, offset) * each[offset];
        if (length <= 8)
        {
            std::memcpy(output, &low, sizeof(low));
            return;
        }
        static constexpr unsigned char steps[]{ 0, 16, 16, 15, 16, 15, 12, 14 };
        step = steps[offset];
        const lzo_uint begun = 8 % offset;
        high = low >> begun * 8 | low << (offset - begun) * 8;
    }

    const __m128i bytes = _mm_set_epi64x(static_cast<std::int64_t>(high), static_cast<std::int64_t>(low));
    lzo_uint done = 0;
    do
    {
        _mm_storeu_si128(reinterpret_cast<__m128i*>(output + done), bytes);
        done += step;
    } while (done < length);
}

ICF void copy_match_wild(unsigned char* output, lzo_uint length, lzo_uint offset)
{
    if (offset >= sizeof(__m128i))
        copy_wild(output, output - offset, length);
    else if (length <= 8 && offset >= length)
    {
        const std::uint64_t value = load_8(output - offset);
        std::memcpy(output, &value, sizeof(value));
    }
    else
        copy_repeated(output, length, offset);
}

// What the first byte of a match, 16 or more, says of it.
struct MatchHead
{
    unsigned char length; // 0: it is told by the bytes that follow
    std::uint16_t offset; // to be added to that of the bytes that follow
};
constexpr auto matchHeads = []
{
    std::array<MatchHead, 256> heads{};
    for (unsigned token = 16; token < heads.size(); ++token)
    {
        const unsigned few = token & (token >= 32 ? 31 : 7);
        if (token >= 64)
            heads[token] = { static_cast<unsigned char>((token >> 5) + 1), 1 };
        else
            heads[token] = { static_cast<unsigned char>(few ? few + 2 : 0),
                static_cast<std::uint16_t>(token >= 32 ? 1 : 0x4000 + ((token & 8) << 11)) };
    }
    return heads;
}();

// What an instruction stands after: the meaning of one below 16 depends on it.
enum class After
{
    Match,       // with no literals behind it
    FewLiterals, // the one to three that a match brings along
    Run
};

// An instruction that begins before inputFast and outputFast stays in the buffers, unless it has a length of its own: at
// the most a run of 18 bytes and a match of 33 are followed by three literals and the three bytes the checked loop expects.
constexpr lzo_uint inputMargin = 48, outputMargin = 72;

// Goes on while there is that much room and nothing to refuse, and stops where an instruction begins.
inline After decompress_fast(const unsigned char*& inputAt, const unsigned char* const inputFast, unsigned char*& outputAt,
    unsigned char* const outputFast, const unsigned char* const destination, After after)
{
    const unsigned char* input = inputAt;
    unsigned char* output = outputAt;

    while (input < inputFast && output < outputFast)
    {
        lzo_uint token = *input;
        lzo_uint few;
        if (token < 16 && after == After::Match)
        {
            const unsigned char* run = input + 1;
            lzo_uint length = token + 3;
            if (token == 0)
            {
                while (*run == 0 && run < inputFast)
                    ++run;
                length = static_cast<lzo_uint>(run - input - 1) * 255 + 18 + *run;
                ++run;
                if (static_cast<std::ptrdiff_t>(length) > inputFast - run || static_cast<std::ptrdiff_t>(length) > outputFast - output)
                    break;
            }
            if (length < 256)
                copy_wild(output, run, length);
            else
                std::memcpy(output, run, length);
            output += length;
            input = run + length;
            after = After::Run;
            token = *input;
        }

        if (token < 16)
        {
            const bool of_run = after == After::Run;
            const lzo_uint offset = 1 + (token >> 2) + (input[1] << 2) + (of_run ? 0x0800 : 0);
            if (offset > static_cast<lzo_uint>(output - destination))
                break;
            const unsigned char* const match = output - offset;
            output[0] = match[0];
            output[1] = match[1];
            output[2] = match[2];
            output += of_run ? 3 : 2;
            input += 2;
            few = token & 3;
        }
        else
        {
            const MatchHead& head = matchHeads[token];
            lzo_uint length = head.length;
            const unsigned char* last = input; // the byte before those of the offset, or the one that shares its bits with it
            if (!length)
            {
                ++last;
                while (*last == 0 && last < inputFast)
                    ++last;
                length = static_cast<lzo_uint>(last - input - 1) * 255 + 2 + (token >= 32 ? 31 : 7) + *last;
                if (last >= inputFast || static_cast<std::ptrdiff_t>(length) > outputFast - output)
                    break;
            }
            // Which of the two forms it has is computed, not branched on: it is as good as random.
            std::uint32_t bytes;
            std::memcpy(&bytes, last, sizeof(bytes));
            const lzo_uint near_by = (bytes >> 2 & 7) | (bytes >> 5 & 0x7f8), far_off = bytes >> 10 & 0x3fff;
            const lzo_uint offset = (token >= 64 ? near_by : far_off) + head.offset;
            // (Of 0x4000 is the end of the stream too.)
            if (offset > static_cast<lzo_uint>(output - destination) || offset == 0x4000)
                break;
            copy_match_wild(output, length, offset);
            output += length;
            const lzo_uint two_more = token < 64;
            input = last + 2 + two_more;
            few = bytes >> two_more * 8 & 3;
        }

        std::memcpy(output, input, 4);
        input += few;
        output += few;
        after = few ? After::FewLiterals : After::Match;
    }

    inputAt = input;
    outputAt = output;
    return after;
}

// Prefix = false: the safe decoder. Prefix = true: the output is a window over the start of the
// stream; the run that does not fit is clipped at the window's end instead of being refused, so the
// window fills completely whenever the stream holds that many bytes. Only the output-overrun paths
// differ, so the safe decoder's loop is untouched.
template <bool Prefix>
inline int decompress(const lzo_bytep source, lzo_uint sourceLength,
    lzo_bytep destination, lzo_uintp destinationLength)
{
    auto* output = destination;
    const auto* input = source;
    const auto* const inputEnd = source + sourceLength;
    auto* const outputEnd = destination + *destinationLength;
    const unsigned char* match = nullptr;
    lzo_uint matchOffset = 0;
    lzo_uint token;
    After after;

    const bool roomy = sourceLength > inputMargin && *destinationLength > outputMargin;
    const auto* const inputFast = roomy ? inputEnd - inputMargin : source;
    auto* const outputFast = roomy ? outputEnd - outputMargin : destination;

    *destinationLength = 0;

#define XR_LZO_NEED_INPUT(count) \
    do \
    { \
        if (static_cast<lzo_uint>(inputEnd - input) < static_cast<lzo_uint>(count)) \
            goto input_overrun; \
    } while (false)

#define XR_LZO_NEED_LITERAL_OUTPUT(count) \
    do \
    { \
        if (static_cast<lzo_uint>(outputEnd - output) < static_cast<lzo_uint>(count)) \
            goto literal_overrun; \
    } while (false)

#define XR_LZO_NEED_MATCH_OUTPUT(count) \
    do \
    { \
        if (static_cast<lzo_uint>(outputEnd - output) < static_cast<lzo_uint>(count)) \
            goto match_overrun; \
    } while (false)

#define XR_LZO_TEST_INPUT_LENGTH(value) \
    do \
    { \
        if ((value) > std::numeric_limits<lzo_uint>::max() - 511) \
            goto input_overrun; \
    } while (false)

#define XR_LZO_TEST_OUTPUT_LENGTH(value) \
    do \
    { \
        if ((value) > std::numeric_limits<lzo_uint>::max() - 511) \
            goto output_overrun; \
    } while (false)

#define XR_LZO_SET_MATCH() \
    do \
    { \
        if (!matchOffset || matchOffset > static_cast<lzo_uint>(output - destination)) \
            goto lookbehind_overrun; \
        match = output - matchOffset; \
    } while (false)

    XR_LZO_NEED_INPUT(1);
    if (*input > 17)
    {
        token = *input++ - 17;
        if (token < 4)
            goto match_next;
        XR_LZO_NEED_LITERAL_OUTPUT(token);
        XR_LZO_NEED_INPUT(token + 3);
        copy_literal_run(output, input, token);
        goto first_literal_run;
    }

    for (;;)
    {
        after = After::Match;
proceed:
        if (input < inputFast && output < outputFast)
            after = decompress_fast(input, inputFast, output, outputFast, destination, after);
        if (after == After::Run)
            goto first_literal_run;
        if (after == After::FewLiterals)
        {
            token = *input++;
            goto match_token;
        }

        XR_LZO_NEED_INPUT(3);
        token = *input++;
        if (token >= 16)
            goto match_token;

        if (token == 0)
        {
            while (*input == 0)
            {
                token += 255;
                ++input;
                XR_LZO_TEST_INPUT_LENGTH(token);
                XR_LZO_NEED_INPUT(1);
            }
            token += 15 + *input++;
        }

        XR_LZO_NEED_LITERAL_OUTPUT(token + 3);
        XR_LZO_NEED_INPUT(token + 6);
        copy_literal_run(output, input, token + 3);

first_literal_run:
        token = *input++;
        if (token >= 16)
            goto match_token;

        matchOffset = 1 + 0x0800 + (token >> 2) + (*input++ << 2);
        XR_LZO_SET_MATCH();
        XR_LZO_NEED_MATCH_OUTPUT(3);
        *output++ = *match++;
        *output++ = *match++;
        *output++ = *match;
        goto match_done;

        for (;;)
        {
match_token:
            if (token >= 64)
            {
                matchOffset = 1 + ((token >> 2) & 7) + (*input++ << 3);
                token = (token >> 5) - 1;
                XR_LZO_SET_MATCH();
                XR_LZO_NEED_MATCH_OUTPUT(token + 2);
                goto copy_match;
            }

            if (token >= 32)
            {
                token &= 31;
                if (token == 0)
                {
                    while (*input == 0)
                    {
                        token += 255;
                        ++input;
                        XR_LZO_TEST_OUTPUT_LENGTH(token);
                        XR_LZO_NEED_INPUT(1);
                    }
                    token += 31 + *input++;
                    XR_LZO_NEED_INPUT(2);
                }
                matchOffset = 1 + (input[0] >> 2) + (input[1] << 6);
                input += 2;
            }
            else if (token >= 16)
            {
                matchOffset = (token & 8) << 11;
                token &= 7;
                if (token == 0)
                {
                    while (*input == 0)
                    {
                        token += 255;
                        ++input;
                        XR_LZO_TEST_OUTPUT_LENGTH(token);
                        XR_LZO_NEED_INPUT(1);
                    }
                    token += 7 + *input++;
                    XR_LZO_NEED_INPUT(2);
                }
                matchOffset += (input[0] >> 2) + (input[1] << 6);
                input += 2;
                if (!matchOffset)
                    goto eof_found;
                matchOffset += 0x4000;
            }
            else
            {
                matchOffset = 1 + (token >> 2) + (*input++ << 2);
                XR_LZO_SET_MATCH();
                XR_LZO_NEED_MATCH_OUTPUT(2);
                *output++ = *match++;
                *output++ = *match;
                goto match_done;
            }

            XR_LZO_SET_MATCH();
            XR_LZO_NEED_MATCH_OUTPUT(token + 2);

copy_match:
            copy_match(output, match, token + 2, matchOffset);

match_done:
            token = input[-2] & 3;
            if (token == 0)
                break;

match_next:
            XR_LZO_NEED_LITERAL_OUTPUT(token);
            XR_LZO_NEED_INPUT(token + 3);
            *output++ = *input++;
            if (token > 1)
            {
                *output++ = *input++;
                if (token > 2)
                    *output++ = *input++;
            }
            after = After::FewLiterals;
            goto proceed;
        }
    }

eof_found:
    *destinationLength = static_cast<lzo_uint>(output - destination);
    if (input == inputEnd)
        return LZO_E_OK;
    return input < inputEnd ? LZO_E_INPUT_NOT_CONSUMED : LZO_E_INPUT_OVERRUN;

literal_overrun:
    if constexpr (Prefix)
    {
        const auto fit = static_cast<lzo_uint>(outputEnd - output);
        XR_LZO_NEED_INPUT(fit);
        copy_literal_run(output, input, fit);
        *destinationLength = static_cast<lzo_uint>(output - destination);
        return LZO_E_OK;
    }
    else
        goto output_overrun;

match_overrun:
    if constexpr (Prefix)
    {
        // A shorter copy of the same match: its first bytes do not depend on the length.
        copy_match(output, match, static_cast<lzo_uint>(outputEnd - output), matchOffset);
        *destinationLength = static_cast<lzo_uint>(output - destination);
        return LZO_E_OK;
    }
    else
        goto output_overrun;

input_overrun:
    *destinationLength = static_cast<lzo_uint>(output - destination);
    return LZO_E_INPUT_OVERRUN;

output_overrun:
    *destinationLength = static_cast<lzo_uint>(output - destination);
    return LZO_E_OUTPUT_OVERRUN;

lookbehind_overrun:
    *destinationLength = static_cast<lzo_uint>(output - destination);
    return LZO_E_LOOKBEHIND_OVERRUN;

#undef XR_LZO_SET_MATCH
#undef XR_LZO_TEST_OUTPUT_LENGTH
#undef XR_LZO_TEST_INPUT_LENGTH
#undef XR_LZO_NEED_MATCH_OUTPUT
#undef XR_LZO_NEED_LITERAL_OUTPUT
#undef XR_LZO_NEED_INPUT
}

inline int decompress_safe(const lzo_bytep source, lzo_uint sourceLength,
    lzo_bytep destination, lzo_uintp destinationLength)
{
    return decompress<false>(source, sourceLength, destination, destinationLength);
}

// The first *destinationLength bytes of the stream (fewer only when the stream is shorter); LZO_E_OK
// for a full window or a complete stream.
inline int decompress_prefix(const lzo_bytep source, lzo_uint sourceLength,
    lzo_bytep destination, lzo_uintp destinationLength)
{
    return decompress<true>(source, sourceLength, destination, destinationLength);
}
}
