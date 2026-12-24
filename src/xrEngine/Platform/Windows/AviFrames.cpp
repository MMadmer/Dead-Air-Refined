// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrEngine/Platform/AviFrames.h"
#include "xrEngine/VideoTexels.h"

#include "xrCore/Platform/Windows/Headers.h"

#include <algorithm>
#include <cstring>
#include <span>
#include <utility>

#include <vfw.h>

namespace Platform
{
namespace
{
constexpr u32 name_of(const char (&name)[5]) { return mmioFOURCC(name[0], name[1], name[2], name[3]); }

u32 number(const std::span<const u8> bytes, const size_t at)
{
    u32 value = 0;
    if (at + sizeof(value) <= bytes.size())
        std::memcpy(&value, bytes.data() + at, sizeof(value));
    return value;
}

// The contents of the first chunk of that name, or of the first list of that kind with its kind before them. A chunk the file
// ends in the middle of is as long as the file has it.
std::span<const u8> chunk(const std::span<const u8> among, const u32 name, const bool list)
{
    for (size_t at = 0; at + 8 <= among.size();)
    {
        const u32 id = number(among, at);
        const size_t size = number(among, at + 4);
        const auto body = among.subspan(at + 8, std::min(size, among.size() - at - 8));
        if (list ? id == name_of("LIST") && number(body, 0) == name && body.size() >= 4 : id == name)
            return body;
        at += 8 + size + (size & 1);
    }
    return {};
}
} // namespace

struct AviFrames::State
{
    FileBytes file;
    std::span<const u8> data; // of the frames, after the kind of their list
    xr_vector<AVIINDEXENTRY> frames;
    u32 width{}, height{};
    double rate{};
    s64 shown{-1};

    HIC codec{};
    BITMAPINFOHEADER out{};
    // What the decoder is told of the film: the header, then the palette or the decoder's own words.
    struct
    {
        BITMAPINFOHEADER header;
        u8 rest[4096];
    } in{};
    xr_vector<u32> picture;
    xr_vector<u8> packed; // what a decoder of three bytes a pixel writes, each row up to a whole word

    ~State()
    {
        if (codec)
        {
            ICDecompressEnd(codec);
            ICClose(codec);
        }
    }

    // A frame without data and one the decoder refuses leave the picture as it is.
    void decode(const u32 frame, u32 flags)
    {
        const AVIINDEXENTRY& entry = frames[frame];
        if (!(entry.dwFlags & AVIIF_KEYFRAME))
            flags |= ICDECOMPRESS_NOTKEYFRAME;
        if (!entry.dwChunkLength)
            flags |= ICDECOMPRESS_NULLFRAME;
        in.header.biSizeImage = entry.dwChunkLength;
        ICDecompress(codec, flags, &in.header, const_cast<u8*>(data.data()) + entry.dwChunkOffset + 8, &out,
            packed.empty() ? static_cast<void*>(picture.data()) : packed.data());
    }

    bool open_codec(const u32 bytes_a_pixel)
    {
        out.biBitCount = WORD(bytes_a_pixel * 8);
        out.biSizeImage = row(bytes_a_pixel) * height;
        for (const u32 mode : {ICMODE_FASTDECOMPRESS, ICMODE_DECOMPRESS})
        {
            codec = ICLocate(ICTYPE_VIDEO, 0, &in.header, &out, WORD(mode));
            if (codec && ICDecompressBegin(codec, &in.header, &out) == ICERR_OK)
                return true;
            if (codec)
                ICClose(std::exchange(codec, nullptr));
        }
        return false;
    }

    [[nodiscard]] u32 row(const u32 bytes_a_pixel) const { return (width * bytes_a_pixel + 3) & ~3u; }

    void unpack()
    {
        for (u32 y = 0; y < height; ++y)
        {
            const u8* from = packed.data() + size_t(y) * row(3);
            for (u32& pixel : std::span(picture).subspan(size_t(y) * width, width))
            {
                pixel = 0xff000000u | u32(from[2]) << 16 | u32(from[1]) << 8 | from[0];
                from += 3;
            }
        }
    }
};

AviFrames::AviFrames() : m_state(std::make_unique<State>()) {}
AviFrames::~AviFrames() = default;

bool AviFrames::open(const FileBytes& file)
{
    State& state = *m_state;
    state.file = file;
    const auto riff = chunk(file.data, name_of("RIFF"), false);
    if (number(riff, 0) != name_of("AVI ") || riff.size() < 4)
        return false;
    const auto inside = riff.subspan(4);
    const auto header = chunk(inside, name_of("hdrl"), true);
    if (header.empty())
        return false;
    const auto stream = chunk(header.subspan(4), name_of("strl"), true);
    if (stream.empty())
        return false;
    const auto film = chunk(header.subspan(4), name_of("avih"), false);
    const auto stream_header = chunk(stream.subspan(4), name_of("strh"), false);
    const auto format = chunk(stream.subspan(4), name_of("strf"), false);
    state.data = chunk(inside, name_of("movi"), true);
    const auto index = chunk(inside, name_of("idx1"), false);

    state.width = number(film, 32);
    state.height = number(film, 36);
    const u32 scale = number(stream_header, 20);
    state.rate = scale ? double(number(stream_header, 24)) / scale : 0.;
    if (!state.width || !state.height || state.width > VideoTexels::LARGEST || state.height > VideoTexels::LARGEST ||
        state.rate <= 0. || format.empty())
        return false;

    // The film ends before the first frame whose data the file does not have.
    for (size_t at = 0; at + sizeof(AVIINDEXENTRY) <= index.size(); at += sizeof(AVIINDEXENTRY))
    {
        AVIINDEXENTRY entry;
        std::memcpy(&entry, index.data() + at, sizeof(entry));
        const u32 kind = entry.ckid >> 16; // of the first stream: "00dc", "00db"
        if (kind != u32('d' | 'c' << 8) && kind != u32('d' | 'b' << 8))
            continue;
        if (u64(entry.dwChunkOffset) + 8 + entry.dwChunkLength > state.data.size())
            break;
        state.frames.push_back(entry);
    }
    if (state.frames.empty())
        return false;

    std::memcpy(&state.in, format.data(), std::min(format.size(), sizeof(state.in)));
    state.in.header.biSize = std::clamp<u32>(state.in.header.biSize, sizeof(state.in.header), sizeof(state.in));
    state.out.biSize = sizeof(state.out);
    state.out.biCompression = BI_RGB;
    state.out.biPlanes = 1;
    state.out.biWidth = LONG(state.width);
    state.out.biHeight = LONG(state.height);
    // The codecs of Windows itself write no more than three bytes a pixel.
    if (!state.open_codec(4))
    {
        if (!state.open_codec(3))
            return false;
        state.packed.assign(state.out.biSizeImage, 0);
    }
    state.picture.assign(size_t(state.width) * state.height + 1, 0);
    return true;
}

u32 AviFrames::width() const { return m_state->width; }
u32 AviFrames::height() const { return m_state->height; }
u32 AviFrames::count() const { return u32(m_state->frames.size()); }
double AviFrames::rate() const { return m_state->rate; }
u32* AviFrames::pixels() const { return m_state->picture.data(); }

void AviFrames::show(const u32 frame)
{
    // From the key frame before it, or from the frame after the one that is in the picture.
    State& state = *m_state;
    u32 first = frame;
    while (first > 0 && !(state.frames[first].dwFlags & AVIIF_KEYFRAME) && state.shown + 1 != first)
        --first;
    for (; first < frame; ++first)
        state.decode(first, ICDECOMPRESS_PREROLL | ICDECOMPRESS_HURRYUP);
    state.decode(frame, 0);
    if (!state.packed.empty())
        state.unpack();
    state.shown = frame;
}
} // namespace Platform
