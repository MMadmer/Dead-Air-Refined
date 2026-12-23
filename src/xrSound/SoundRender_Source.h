#pragma once

#include "Sound.h"
#include "SoundCache.h"
#include "SoundCatalog.h"

// The streamer mode's word on one source, asked the first time the mode is on when it starts (SoundRender_Rights.cpp)
// and kept: a name is matched once.
struct SoundStreamerWord
{
    enum : u8
    {
        Unasked,
        Free,
        Copyrighted, // with `instead`, a replacement plays in its place; without, it does not play
    };
    std::atomic<u8> state{ Unasked };
    std::atomic<class CSoundRender_Source*> instead{};
};

// A sound of the game: its file and what the file, or a module's description of it, says. It stays for as long as the
// sound engine does.
class CSoundRender_Source final : public CSound_source
{
    shared_str m_path;
    shared_str m_name;
    SoundHeader m_header;

public:
    mutable SoundStreamerWord streamer_word;
    SoundSample sample;

    // `name`: under $level$ or $game_sounds$, in lower case and without the extension.
    bool load(pcstr name, SoundCatalog& catalog);

    [[nodiscard]] const SoundHeader& header() const { return m_header; }
    [[nodiscard]] pcstr path() const { return m_path.c_str(); }

    [[nodiscard]] pcstr file_name() const override { return m_name.c_str(); }
    [[nodiscard]] float length_sec() const override { return float(double(m_header.frames) / m_header.rate); }
    [[nodiscard]] u16 channels_num() const override { return u16(m_header.channels); }
    [[nodiscard]] u32 game_type() const override { return m_header.game_type; }
};
