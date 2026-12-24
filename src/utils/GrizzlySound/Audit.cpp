// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/xrCore.h"

#include "Audit.h"

#include "tests/sound/SoundScene.h"
#include "xrSound/Sound.h"
#include "xrSound/SoundAcoustics.h"
#include "xrSound/SoundMixTable.h"
#include "xrSound/SoundRender_Source.h"

#include <map>

namespace
{
constexpr u32 RATE = 48000, CHANNELS = 2;
constexpr float FRAME = 1.f / 60.f;    // seconds
constexpr float TURNED_DOWN = .25f;    // the player's volume: nothing comes near the ceiling of the mix
constexpr float AHEAD = 1.5f;          // decibels one channel straight ahead is quieter by in two speakers
constexpr float BESIDE = 1.f;          // metres
constexpr float FAR_AWAY = .75f;       // of the way it is heard
constexpr float A_PART = 8.f;          // seconds: as much of a sound tells how it gets quieter
constexpr float LATER = .25f;          // seconds: the way of a hundred metres and what a voice begins with
constexpr float SOUND_SPEED = 330.f;   // metres a second
constexpr float OFF = 3.f;             // decibels a sound may be off its rule
constexpr u32 LAST_FRAMES = 90;        // of a sound that was stopped

// An open place without a wall, and the player in it.
class Place
{
    CSoundManager m_manager;
    Flags32 m_flags{ psSoundFlags };
    u32 m_range{ psSoundRange };
    float m_volume{ psSoundVEffects };
    xr_vector<float> m_samples;
    xr_vector<SoundLevel> m_levels;
    bool m_open{};

    void step(float* samples, u32 frames)
    {
        m_manager.StepOffline({}, { 0.f, 0.f, 1.f }, { 0.f, 1.f, 0.f }, FRAME);
        m_manager.MixOffline(samples, frames);
    }

public:
    Place()
    {
        if (!sound_check::read_game_tables(m_manager))
            return;
        m_manager.CreateOffline({ RATE, CHANNELS });
        m_open = m_manager.IsSoundEnabled();
        if (!m_open)
            return;
        ::Random.seed(1);
        psSoundFlags.set(ss_EFX, false);
        psSoundRange = u32(SoundRanges::Headphones); // the only one that changes nothing under its ceiling
        psSoundVEffects = TURNED_DOWN;
        DefaultSoundScene = GEnv.Sound->create_scene();
    }

    ~Place()
    {
        if (m_open)
            GEnv.Sound->destroy_scene(DefaultSoundScene);
        m_manager.Destroy();
        psSoundFlags = m_flags;
        psSoundRange = m_range;
        psSoundVEffects = m_volume;
    }

    [[nodiscard]] bool open() const { return m_open; }
    [[nodiscard]] const SoundRules& rules() const { return m_manager.Rules(); }

    // LUFS it has where it is loud, in its first `seconds`.
    float hear(ref_sound& sound, float metres, float seconds)
    {
        constexpr u32 frame = u32(RATE * FRAME);
        const u32 frames = u32((seconds + metres / SOUND_SPEED + LATER) / FRAME) + 1;
        m_samples.resize(size_t(frames) * frame * CHANNELS);
        sound.play_at_pos(nullptr, { 0.f, 0.f, metres });
        for (u32 i = 0; i < frames; ++i)
            step(m_samples.data() + size_t(i) * frame * CHANNELS, frame);
        sound.stop();
        xr_vector<float> rest(size_t(frame) * CHANNELS);
        CSound_stats stats{};
        for (u32 i = 0; i < LAST_FRAMES; ++i)
        {
            step(rest.data(), frame);
            GEnv.Sound->statistic(&stats, nullptr);
            if (i && !stats._rendered)
                break;
        }

        m_levels.assign(size_t(double(frames) * FRAME / SoundLevels::SLICE) + 1, {});
        SoundLevels meter;
        meter.start(RATE, CHANNELS);
        meter.measure(m_samples, m_levels);
        const float ahead = sound._handle()->channels_num() == 1 ? AHEAD : 0.f;
        return SoundFindings::of(m_samples, RATE, CHANNELS, m_levels).loudness - gain_to_decibels(TURNED_DOWN) + ahead;
    }
};
} // namespace

int audit(const std::string& part, const std::string& share)
{
    Place place;
    if (!place.open())
    {
        puts("the tables of the sound cannot be read: --game or --tables says where they are");
        return 2;
    }
    struct Count
    {
        u32 all{}, off{};
    };
    std::map<xr_string, Count> counts;
    u32 off = 0;

    FS_FileSet files;
    FS.file_list(files, "$game_sounds$", FS_ListFiles, "*.ogg");
    u32 mine = 0, shares = 1, number = 0;
    std::sscanf(share.c_str(), "%u/%u", &mine, &shares);
    puts("sound\trule\tseconds\tchannels\trecorded\tchanged by\tbeside\twhole up to\tthere\theard up to\tfar away\tit is");
    for (const FS_File& file : files)
    {
        if (!part.empty() && file.name.find(part.c_str()) == xr_string::npos)
            continue;
        if (number++ % std::max(shares, 1u) != mine)
            continue;
        const xr_string name = file.name.substr(0, file.name.rfind('.'));
        ref_sound sound;
        sound.create(name.c_str(), st_Effect, sg_SourceType);
        const auto* source = static_cast<const CSoundRender_Source*>(sound._handle());
        if (!source)
        {
            printf("%s\t\t\t\t\t\t\t\t\t\t\tnot to be played\n", name.c_str());
            ++off;
            continue;
        }

        const SoundRule& rule = place.rules().rules()[source->rule(SoundRules::NONE, source->game_type())];
        const float whole = source->min_distance(rule), silent = source->max_distance(rule);
        const float seconds = source->length_sec(), few = std::min(seconds, A_PART);
        const float loud = place.hear(sound, std::min(BESIDE, whole), seconds);
        const float beside = few < seconds ? place.hear(sound, std::min(BESIDE, whole), few) : loud;
        const float there = place.hear(sound, whole, few), away = place.hear(sound, silent * FAR_AWAY, few);

        const SoundFindings found = source->findings() ? *source->findings() : SoundFindings();
        const float recorded = found.loudness + gain_to_decibels(source->header().base_volume);
        const bool in_the_head = source->channels_num() == 2 && rule.spread < 0.f;
        const pcstr verdict = recorded < rule.silence                              ? "silent" :
            rule.within >= 0.f && std::abs(loud - rule.loudness) > rule.within + OFF ? "off its rule" :
            there > beside + OFF                                                   ? "louder at a distance" :
            !in_the_head && silent > whole * 2.f && away > there - 1.f             ? "as loud far away" :
                                                                                     "";
        const bool wrong = *verdict && recorded >= rule.silence;
        printf("%s\t%s\t%.2f\t%u\t%.1f\t%+.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%s\n", name.c_str(), rule.name.c_str(),
            seconds, u32(source->channels_num()), recorded, gain_to_decibels(source->level(rule)), loud, whole, there,
            silent, away, verdict);
        Count& count = counts[rule.name];
        ++count.all;
        count.off += wrong;
        off += wrong;
    }
    for (const auto& [rule, count] : counts)
        fprintf(stderr, "%-18s %6u sounds, %u off it\n", rule.empty() ? "(none)" : rule.c_str(), count.all, count.off);
    return off ? 1 : 0;
}
