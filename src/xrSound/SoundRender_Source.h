#pragma once

#include "Sound.h"
#include "SoundCache.h"
#include "SoundCatalog.h"
#include "SoundRules.h"

#include "xrCore/Tuning.h"

#include <algorithm>
#include <array>

namespace XMS::Assets
{
struct Sound;
}

// configs\engine\sound_playing.ltx
struct SoundReachData
{
    float least;

    void Read(const Tuning::Section& in) { in(least, "least", .001f); }
};
inline const Tuning::Table<SoundReachData> g_sound_reach{"engine_sound_reach"};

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
    u8 m_bus{ SoundMixTable::NONE };
    // Of its description or its whole name, of a part of the name, and of what nothing tells the kind of.
    u8 m_own_rule{ SoundRules::NONE }, m_rule{ SoundRules::NONE }, m_other_rule{ SoundRules::NONE };
    bool m_own_min{}, m_own_max{}; // a module's description gives the distance
    float m_own_volume{ 1.f };     // of the recording, beside what a description makes of it
    SoundCatalog* m_catalog{};
    SoundCut m_asked; // of its ends

    enum Examined : u8
    {
        No,
        Writing,
        Yes,
    };
    std::atomic<u8> m_examined{ No };
    SoundFindings m_findings;

    void describe(const XMS::Assets::Sound& description);

public:
    mutable SoundStreamerWord streamer_word;
    SoundSample sample;
    SoundJob examination;

    // `name`: the game's one, under $level$ or $game_sounds$.
    bool load(pcstr name, SoundCatalog& catalog);

    [[nodiscard]] const SoundHeader& header() const { return m_header; }
    [[nodiscard]] pcstr path() const { return m_path.c_str(); }
    // That its description puts it on; NONE without a word of it.
    [[nodiscard]] u8 bus() const { return m_bus; }
    // Whose kind it is: what is said of this very sound, else what whoever plays it has it for (`used`, NONE without a
    // word of his), else what is said of names like it, else the type it plays with tells.
    [[nodiscard]] u8 rule(u8 used, u32 type) const;
    // The table or its description knows the very recording, or names like it: not only what it is used for.
    [[nodiscard]] bool known() const { return m_own_rule != SoundRules::NONE || m_rule != SoundRules::NONE; }
    [[nodiscard]] float min_distance(const SoundRule& rule) const
    {
        return m_own_min ? m_header.min_distance : rule.whole.hold(m_header.min_distance);
    }
    [[nodiscard]] float max_distance(const SoundRule& rule) const
    {
        const float most = m_own_max ? m_header.max_distance : rule.silent.hold(m_header.max_distance);
        return std::max(most, min_distance(rule));
    }

    // What is known of its samples; none until somebody has looked at them. From any thread, and whoever is the first to
    // look is believed.
    [[nodiscard]] const SoundFindings* findings() const
    {
        return m_examined.load(std::memory_order_acquire) == Yes ? &m_findings : nullptr;
    }
    void learn(const SoundFindings& findings);
    [[nodiscard]] const SoundCut& asked_cut() const { return m_asked; }
    // How many times louder a rule has it, together with another recording that plays as its other side. Once both are
    // known.
    [[nodiscard]] float level(const SoundRule& rule, const CSoundRender_Source* beside = nullptr) const;
    [[nodiscard]] double seconds() const { return double(m_header.frames) / m_header.rate; }

    [[nodiscard]] pcstr file_name() const override { return m_name.c_str(); }
    [[nodiscard]] float length_sec() const override { return float(seconds()); }
    [[nodiscard]] u16 channels_num() const override { return u16(m_header.channels); }
    [[nodiscard]] u32 game_type() const override { return m_header.game_type; }
};

// What one playing plays: the sound and the tails attached to it, one after another. Every place in it is in seconds of
// the sound itself, whatever speed it plays at.
struct SoundChain
{
    static constexpr u32 MAX_PARTS = 3;

    std::array<CSoundRender_Source*, MAX_PARTS> parts{};
    u32 count{};
    CSoundRender_Source* first{}; // that was ever in it: the others were made to follow it and are as much louder

    void add(CSoundRender_Source* source)
    {
        if (!source || count == MAX_PARTS)
            return;
        parts[count++] = source;
        if (!first)
            first = source;
    }

    void drop_front()
    {
        std::shift_left(parts.begin(), parts.begin() + count, 1);
        parts[--count] = nullptr;
    }

    [[nodiscard]] double length() const
    {
        double seconds = 0.;
        for (u32 i = 0; i < count; ++i)
            seconds += parts[i]->seconds();
        return seconds;
    }
};
