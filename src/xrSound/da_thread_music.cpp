// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundDevice.h"
#include "SoundFile.h"
#include "SoundRender_Core.h"

#include "xrCore/XMS/xms_play_order.h"

#include <chrono>
#include <mutex>
#include <thread>

namespace
{
constexpr u32 BLOCKS = 8;
constexpr float BLOCK_SECONDS = .25f;
constexpr auto TICK = std::chrono::milliseconds(10);
constexpr float FADE_OUT = .25f; // seconds

// One list of tracks, played until it is told to go: a thread and a context of its own on the output the game plays on.
// The sound engine stands still for as long as a loading step takes, and the volume of its own context is off then.
class Player
{
    using Clock = std::chrono::steady_clock;

    xr_vector<DaThreadMusicTrack> m_tracks;
    bool m_next;
    xr_string m_order_key;
    bool m_in_order;
    std::atomic<Clock::time_point> m_fade_from{ Clock::time_point::max() };
    std::atomic_bool m_quit{};
    std::thread m_thread;

    float fade() const
    {
        const Clock::time_point from = m_fade_from.load(std::memory_order_relaxed);
        if (from == Clock::time_point::max())
            return 1.f;
        return std::max(1.f - std::chrono::duration<float>(Clock::now() - from).count() / FADE_OUT, 0.f);
    }

    // the list's next track, where the list stood when the game last played it
    size_t pick() const
    {
        xr_vector<XMS::OrderTrack> order;
        order.reserve(m_tracks.size());
        for (const DaThreadMusicTrack& track : m_tracks)
            order.push_back({ track.name, track.weight });
        const size_t at = XMS::NextInOrder(m_order_key.c_str(), order, m_in_order);
        return at < m_tracks.size() ? at : 0;
    }

    // false when playing should end: told to, or the track cannot be played
    bool play(ALuint source, const DaThreadMusicTrack& track) const
    {
        string_path path;
        SoundFile file;
        if (!FS.exist(path, "$game_sounds$", track.name.c_str(), ".ogg") || !file.open(path))
        {
            Msg("! [screens] no sound %s", track.name.c_str());
            return false;
        }
        Msg("* [screens] music: %s", track.name.c_str());

        std::array<ALuint, BLOCKS> buffers;
        alGenBuffers(BLOCKS, buffers.data());
        const u32 frames = u32(file.rate() * BLOCK_SECONDS);
        xr_vector<float> samples(size_t(frames) * file.channels());
        u32 used = 0;
        bool ended = false, over = false;
        for (float k = 1.f; !over && (k = fade()) > 0.f && !m_quit.load(std::memory_order_relaxed);)
        {
            alSourcef(source, AL_GAIN, std::clamp(psSoundVFactor * psSoundVMusic, 0.f, 1.f) * track.volume * k);

            ALint processed = 0;
            alGetSourcei(source, AL_BUFFERS_PROCESSED, &processed);
            while (!ended && (used < BLOCKS || processed > 0))
            {
                ALuint buffer = 0;
                if (used < BLOCKS)
                    buffer = buffers[used++];
                else
                {
                    alSourceUnqueueBuffers(source, 1, &buffer);
                    --processed;
                }
                const u32 got = file.read(samples.data(), frames);
                ended = got < frames;
                alBufferData(buffer, file.channels() == 1 ? AL_FORMAT_MONO_FLOAT32 : AL_FORMAT_STEREO_FLOAT32,
                    samples.data(), ALsizei(size_t(got) * file.channels() * sizeof(float)), ALsizei(file.rate()));
                alSourceQueueBuffers(source, 1, &buffer);
            }

            ALint state = 0;
            alGetSourcei(source, AL_SOURCE_STATE, &state);
            if (state != AL_PLAYING)
            {
                over = ended && state == AL_STOPPED;
                if (!over)
                    alSourcePlay(source);
            }
            std::this_thread::sleep_for(TICK);
        }
        alSourceRewind(source);
        alSourcei(source, AL_BUFFER, 0);
        alDeleteBuffers(BLOCKS, buffers.data());
        return over;
    }

    void run() const
    {
        if (!SoundRender || !SoundRender->bPresent)
            return;
        const SoundDevice& device = SoundRender->device();
        ALCcontext* context = device.open_thread_context();
        if (!context)
        {
            Msg("! [screens] the device takes no second player for the loading screen's music");
            return;
        }
        ALuint source = 0;
        alGenSources(1, &source);
        alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
        alSourcei(source, AL_DIRECT_CHANNELS_SOFT, AL_REMIX_UNMATCHED_SOFT);
        size_t current = pick();
        while (play(source, m_tracks[current]))
            if (m_next && m_tracks.size() > 1)
                current = pick();
        alDeleteSources(1, &source);
        device.close_thread_context(context);
    }

public:
    Player(const xr_vector<DaThreadMusicTrack>& tracks, bool next, const xr_string& order_key, bool in_order)
        : m_tracks(tracks), m_next(next), m_order_key(order_key), m_in_order(in_order), m_thread([this] { run(); })
    {
    }
    ~Player()
    {
        m_quit = true;
        m_thread.join();
    }
    void fade_out()
    {
        Clock::time_point never = Clock::time_point::max();
        m_fade_from.compare_exchange_strong(never, Clock::now());
    }
};

std::mutex s_lock;
std::unique_ptr<Player> s_player;
} // namespace

void da_thread_music_play(const xr_vector<DaThreadMusicTrack>& tracks, bool next_track, const xr_string& order_key, bool in_order)
{
    // the streamer mode: a copyrighted track gives way to its replacement or is passed over; none left is silence
    xr_vector<DaThreadMusicTrack> playable;
    playable.reserve(tracks.size());
    for (const DaThreadMusicTrack& track : tracks)
    {
        if (!psSoundStreamerMode || !snd_copyrighted(track.name.c_str()))
            playable.push_back(track);
        else if (xr_string instead = snd_replacement(track.name.c_str()); !instead.empty())
            playable.push_back({ std::move(instead), track.weight, track.volume });
        else
            Msg("* [screens] music: %s is copyrighted - passed over", track.name.c_str());
    }
    std::lock_guard guard(s_lock);
    s_player.reset();
    if (!playable.empty())
        s_player = std::make_unique<Player>(playable, next_track, order_key, in_order);
}

void da_thread_music_stop()
{
    std::lock_guard guard(s_lock);
    if (s_player)
        s_player->fade_out();
}

void da_thread_music_shutdown()
{
    std::lock_guard guard(s_lock);
    s_player.reset();
}
