// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Samples.h"

#include <charconv>

namespace effects
{
std::optional<Samples> read_picture(const std::string_view file, std::string& why)
{
    constexpr size_t header = 18;
    const auto byte = [&](const size_t at) { return u32(u8(file[at])); };
    if (file.size() < header)
    {
        why = "it is not a picture";
        return {};
    }
    const u32 kind = byte(2), width = byte(12) | byte(13) << 8, height = byte(14) | byte(15) << 8, depth = byte(16) / 8;
    const bool packed = kind == 10 || kind == 11, grey = kind == 3 || kind == 11;
    if ((!grey && kind != 2 && kind != 10) || (grey ? depth != 1 : depth != 3 && depth != 4) || !width || !height || byte(1))
    {
        why = "a picture is a .tga of 24 or 32 bits, or of 8 bits of grey";
        return {};
    }
    Samples made{.size = {width, height, 1}, .width = 4};
    if (size_t(made.count()) * made.width > Samples::most)
    {
        why = std::format("the picture is of {} by {} points, which is too large", width, height);
        return {};
    }
    made.numbers.resize(size_t(made.count()) * made.width);

    const bool upper_first = byte(17) & 0x20;
    size_t at = header + byte(0);
    u32 left = 0; // of a run
    bool same = false;
    for (u32 i = 0; i < made.count(); ++i)
    {
        if (packed && !left)
        {
            if (at >= file.size())
                break;
            same = byte(at) & 0x80;
            left = (byte(at++) & 0x7f) + 1;
        }
        if (at + depth > file.size())
        {
            why = "the picture is cut off";
            return {};
        }
        const u32 row = i / width, point = (upper_first ? row : height - 1 - row) * width + i % width;
        const auto put = [&](const u32 part, const u32 from) { made.numbers[size_t(part) * made.count() + point] = float(from) / 255.f; };
        put(0, byte(at + (grey ? 0 : 2)));
        put(1, byte(at + (grey ? 0 : 1)));
        put(2, byte(at));
        put(3, depth == 4 ? byte(at + 3) : 255);
        if (!packed || !same || left == 1)
            at += depth;
        left -= packed;
    }
    return made;
}

std::optional<Samples> read_field(const std::string_view file, std::string& why)
{
    const char* at = file.data();
    const char* const end = at + file.size();
    const auto next = [&](float& number) {
        while (at < end && (*at == ',' || *at == ' ' || *at == '\t' || *at == '\r' || *at == '\n'))
            ++at;
        const auto [behind, error] = std::from_chars(at, end, number);
        at = behind;
        return error == std::errc();
    };
    float sizes[3], box[6];
    bool reads = true;
    for (float& number : sizes)
        reads = reads && next(number) && number >= 2 && number <= 256;
    for (float& number : box)
        reads = reads && next(number);
    if (!reads || box[0] >= box[3] || box[1] >= box[4] || box[2] >= box[5])
    {
        why = "a field begins with its three sizes, 2 to 256 each, and the two corners of its box";
        return {};
    }
    Samples made{.size = {u32(sizes[0]), u32(sizes[1]), u32(sizes[2])}, .width = 3, .least = {box[0], box[1], box[2]},
        .greatest = {box[3], box[4], box[5]}};
    if (size_t(made.count()) * made.width > Samples::most)
    {
        why = std::format("the field is of {} points, which is too many", made.count());
        return {};
    }
    made.numbers.resize(size_t(made.count()) * made.width);
    for (u32 i = 0; i < made.count(); ++i)
        for (u32 part = 0; part < made.width; ++part)
            if (!next(made.numbers[size_t(part) * made.count() + i]))
            {
                why = std::format("the field has numbers for {} of its {} points", i, made.count());
                return {};
            }
    return made;
}
} // namespace effects
