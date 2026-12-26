// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Samples.h"

#include "xrCore/Animation/Bone.hpp"
#include "xrCore/FMesh.hpp"
#include "xrCore/Math/SurfaceSampler.h"

#include <charconv>
#include <memory>
#include <span>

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

namespace
{
using Part = std::unique_ptr<IReader, decltype([](IReader* part) { part->close(); })>;

struct Corner
{
    Fvector place, out;
};

// The triangles of a model's file and of the parts in it, at their full detail: three corners each.
void gather(IReader& model, std::vector<Corner>& corners, const u32 depth)
{
    constexpr u32 deepest = 8;
    if (depth > deepest)
        return;
    if (const Part parts(model.open_chunk(OGF_CHILDREN)); parts)
        for (u32 number = 0;; ++number)
        {
            const Part part(parts->open_chunk(number));
            if (!part)
                break;
            gather(*part, corners, depth + 1);
        }
    if (!model.find_chunk(OGF_VERTICES))
        return;
    const u32 format = model.r_u32();
    u32 size = 0, place = 0;
    switch (format)
    {
    case 1:
    case OGF_VERTEXFORMAT_FVF_1L: size = sizeof(vertBoned1W), place = offsetof(vertBoned1W, P); break;
    case 2:
    case OGF_VERTEXFORMAT_FVF_2L: size = sizeof(vertBoned2W), place = offsetof(vertBoned2W, P); break;
    case 3:
    case OGF_VERTEXFORMAT_FVF_3L: size = sizeof(vertBoned3W), place = offsetof(vertBoned3W, P); break;
    case 4:
    case OGF_VERTEXFORMAT_FVF_4L: size = sizeof(vertBoned4W), place = offsetof(vertBoned4W, P); break;
    case 0x112: size = 32; break; // a place, the way out, the texture's
    default: return;
    }
    const u32 asked = model.r_u32();
    if (asked > size_t(model.elapsed()) / size)
        return;
    std::vector<Corner> known(asked);
    for (Corner& corner : known)
    {
        std::memcpy(&corner, static_cast<const u8*>(model.pointer()) + place, sizeof(corner));
        model.advance(size);
    }
    if (!model.find_chunk(OGF_INDICES))
        return;
    const u32 indices = model.r_u32();
    if (indices > size_t(model.elapsed()) / sizeof(u16))
        return;
    std::vector<u16> all(indices);
    model.r(all.data(), all.size() * sizeof(u16));
    // Of the pieces of a model that loses detail the first is the whole of it.
    std::span<const u16> drawn = all;
    if (const size_t pieces = model.find_chunk(OGF_SWIDATA); pieces >= 20 + sizeof(FSlideWindow))
    {
        model.advance(20);
        FSlideWindow whole;
        model.r(&whole, sizeof(whole));
        if (size_t(whole.offset) + size_t(whole.num_tris) * 3 <= all.size())
            drawn = drawn.subspan(whole.offset, size_t(whole.num_tris) * 3);
    }
    for (size_t i = 0; i + 3 <= drawn.size(); i += 3)
        if (std::max({drawn[i], drawn[i + 1], drawn[i + 2]}) < known.size())
            for (size_t k = 0; k < 3; ++k)
                corners.push_back(known[drawn[i + k]]);
}
} // namespace

std::optional<Samples> read_surface(const std::string_view file, std::string& why)
{
    IReader model(const_cast<char*>(file.data()), file.size());
    std::vector<Corner> corners;
    gather(model, corners, 0);
    SurfaceSampler sampler;
    for (size_t i = 0; i < corners.size(); i += 3)
        sampler.add(corners[i].place, corners[i + 1].place, corners[i + 2].place);
    if (!(sampler.area_of_all() > 0))
    {
        why = "it is not a model with a surface";
        return {};
    }
    Samples made;
    made.size = {4096, 1, 1};
    made.width = 6;
    made.numbers.resize(size_t(made.count()) * made.width);
    for (u32 i = 0; i < made.count(); ++i)
    {
        const SurfaceSampler::Point point = sampler[i];
        const Corner* const of = &corners[size_t(point.triangle) * 3];
        const Fvector place = point.between(of[0].place, of[1].place, of[2].place);
        Fvector out = point.between(of[0].out, of[1].out, of[2].out);
        out.normalize_safe();
        for (u32 axis = 0; axis < 3; ++axis)
        {
            made.numbers[size_t(axis) * made.count() + i] = place[axis];
            made.numbers[size_t(axis + 3) * made.count() + i] = out[axis];
        }
    }
    return made;
}
} // namespace effects
