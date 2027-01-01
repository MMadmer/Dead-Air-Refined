// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundFile.h"

#include "xrCore/Tuning.h"

namespace
{
constexpr ov_callbacks CALLBACKS = {
    [](void* to, size_t size, size_t count, void* source) -> size_t {
        auto& reader = *static_cast<IReader*>(source);
        const size_t blocks = std::min(size_t(reader.elapsed()) / size, count);
        reader.r(to, blocks * size);
        return blocks;
    },
    [](void* source, ogg_int64_t offset, int whence) -> int {
        auto& reader = *static_cast<IReader*>(source);
        const ogg_int64_t from = whence == SEEK_CUR ? reader.tell() : whence == SEEK_END ? reader.length() : 0;
        const ogg_int64_t to = from + offset;
        if (to < 0 || to > ogg_int64_t(reader.length()))
            return -1;
        reader.seek(size_t(to));
        return 0;
    },
    nullptr,
    [](void* source) -> long { return long(static_cast<IReader*>(source)->tell()); },
};

// configs\engine\sound_recordings.ltx
struct SoundCutsData
{
    float after; // frames

    void Read(const Tuning::Section& in) { in(after, "after", 1.f, 65536.f); }
};
const Tuning::Table<SoundCutsData> g_sound_cuts{"engine_sound_cuts"};
} // namespace

bool SoundFile::open(pcstr path)
{
    close();
    m_reader = FS.r_open(path);
    if (!m_reader)
        return false;
    if (ov_open_callbacks(m_reader, &m_vorbis, nullptr, 0, CALLBACKS))
    {
        FS.r_close(m_reader);
        Msg("! SOUND: %s is no Ogg Vorbis file", path);
        return false;
    }

    const vorbis_info* info = ov_info(&m_vorbis, -1);
    const s64 frames = ov_pcm_total(&m_vorbis, -1);
    if (!info || info->rate <= 0 || info->channels < 1 || u32(info->channels) > MAX_CHANNELS || frames <= 0 ||
        frames > s64(u32(-1)))
    {
        Msg("! SOUND: %s cannot be played: %d channels, %lld samples", path, info ? info->channels : 0,
            static_cast<long long>(frames));
        close();
        return false;
    }
    m_rate = u32(info->rate);
    m_channels = u32(info->channels);
    m_frames = u32(frames);
    return true;
}

void SoundFile::close()
{
    if (!m_reader)
        return;
    ov_clear(&m_vorbis);
    FS.r_close(m_reader);
    m_cut = {};
}

std::span<const u8> SoundFile::comment() const
{
    const vorbis_comment* comment = ov_comment(const_cast<OggVorbis_File*>(&m_vorbis), -1);
    if (!comment || !comment->comments)
        return {};
    return { reinterpret_cast<const u8*>(comment->user_comments[0]), size_t(comment->comment_lengths[0]) };
}

pcstr SoundFile::comment(pcstr name) const
{
    vorbis_comment* comment = ov_comment(const_cast<OggVorbis_File*>(&m_vorbis), -1);
    return comment ? vorbis_comment_query(comment, name, 0) : nullptr;
}

void SoundFile::seek(u32 frame)
{
    if (ov_pcm_tell(&m_vorbis) != ogg_int64_t(frame))
        ov_pcm_seek(&m_vorbis, frame);
}

u32 SoundFile::read(float* samples, u32 count)
{
    u32 done = 0;
    float* const start = samples;
    const u32 first = u32(std::max(ov_pcm_tell(&m_vorbis), ogg_int64_t(0)));
    // A file may go on as another stream of fewer channels: the last one it has stands for those it lacks.
    const auto present = [this] { return u32(std::max(ov_info(&m_vorbis, -1)->channels, 1)); };
    while (done < count)
    {
        float** channels;
        const long got = ov_read_float(&m_vorbis, &channels, int(count - done), nullptr);
        // A hole in the data is passed over; the end and anything worse end the reading.
        if (got == OV_HOLE)
            continue;
        if (got <= 0)
            break;
        const u32 last = present() - 1;
        for (u32 channel = 0; channel < m_channels; ++channel)
        {
            const float* const from = channels[std::min(channel, last)];
            float* to = samples + channel;
            for (long i = 0; i < got; ++i, to += m_channels)
                *to = from[i];
        }
        samples += size_t(got) * m_channels;
        done += u32(got);
    }
    if (m_cut != SoundCut())
        silence_ends(start, first, done);
    return done;
}

void SoundFile::silence_ends(float* samples, u32 first, u32 count) const
{
    const auto scale = [&](u32 from, u32 until, auto&& share) {
        for (u32 frame = std::max(from, first); frame < std::min(until, first + count); ++frame)
            for (u32 channel = 0; channel < m_channels; ++channel)
                samples[size_t(frame - first) * m_channels + channel] *= std::clamp(share(float(frame)), 0.f, 1.f);
    };
    const float after = g_sound_cuts->after;
    if (m_cut.head)
        scale(0, m_cut.head + u32(after),
            [after, head = float(m_cut.head)](float frame) { return (frame - head) / after; });
    if (m_cut.tail)
        scale(m_frames - std::min(m_cut.tail + u32(after), m_frames), m_frames,
            [after, end = float(m_frames - std::min(u32(m_cut.tail), m_frames))](
                float frame) { return (end - 1.f - frame) / after; });
}
