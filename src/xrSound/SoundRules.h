// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundMixTable.h"

#include <cfloat>

// What is done with a kind of sounds wherever they play. What a rule leaves out is as the recording has it.
struct SoundRule
{
    // A distance of the recording's own, held between two.
    struct Bounds
    {
        float least{}, most{ FLT_MAX };

        [[nodiscard]] float hold(float metres) const { return std::clamp(metres, least, most); }
    };

    xr_string name;
    float loudness{};     // LUFS a recording is brought to, its own volume included,
    float within{ -1.f }; // or by so many decibels off it; below zero it stays as loud as it is
    Bounds whole;         // metres it is as loud as that up to,
    Bounds silent;        // and is not heard from
    float size_share{ .05f }, size_most{ .5f }; // the radius of what it comes from: of the first distance, but no more
    float falloff{ .75f };  // how fast it gets quieter with the distance: 1 is a point in the open
    float priority{ 1.f };  // against others as loud when there are not voices enough
    float occlusion{ 1.f }; // of what stands in its way
    float spread{ -1.f };   // metres between its two channels in the world; below zero they are in no place there
    u8 bus{ SoundMixTable::NONE };
    u8 place{ SoundMixTable::NONE }; // on the player, for what he does himself; none is in his head
    u8 limit{ SoundMixTable::NONE }; // how many of them there are at once, with all others of that limit
    bool shared{}; // many voices play one recording at once, each at a place of its own in it: a steady noise
    xr_string layers; // the section of what is heard beside it, for who makes it of layers

    // The same for every rule.
    float raise_most{}, highest{}, silence{};

    // Decibels that bring a recording of that loudness to the rule's; `peak` is the highest point of its wave.
    [[nodiscard]] float change(float loudness_now, float peak) const;
};

// How every sound of the game is heard, by its kind and its use: the rules, whose sounds are whose, and what is wrong
// with single files. Read once with the mix and the same from then on, for every thread. The file and its words are
// described in docs/dead-air/SOUND.md, "The rules".
class SoundRules final
{
public:
    static constexpr u8 NONE = u8(-1);
    static constexpr u8 MOST = NONE;

    // Seconds at the ends of a recording that are no part of it.
    struct Cut
    {
        float head{}, tail{};
    };

    // Without a table there is one rule, which changes nothing.
    SoundRules();
    SoundRules(const CInifile& ini, const SoundMixTable& mix);

    [[nodiscard]] const xr_vector<SoundRule>& rules() const { return m_rules; }
    // NONE when there is no rule of that name.
    [[nodiscard]] u8 find(const xr_string& rule) const;

    // Whose a sound is when its whole name is in the table: whatever it is used for; NONE when it is not,
    [[nodiscard]] u8 own(pcstr sound) const;
    // whose by a part of the name; NONE when the type it is played with tells,
    [[nodiscard]] u8 named(pcstr sound) const;
    // whose by that type; NONE when it tells nothing either,
    [[nodiscard]] u8 typed(u32 type) const;
    // and whose then.
    [[nodiscard]] u8 otherwise(pcstr sound) const;

    [[nodiscard]] Cut cut(pcstr sound) const;
    // The recording that stands in for one the game names and does not have, by its name; empty for none.
    [[nodiscard]] xr_string instead(pcstr sound) const;
    // Whether there may be one for a name that begins so.
    [[nodiscard]] bool replaces(std::string_view beginning) const;

private:
    // The closest mask of a list counts: the one that gives the most of the name.
    template <typename Value>
    using ByName = xr_vector<std::pair<xr_string, Value>>;

    xr_vector<SoundRule> m_rules;
    ByName<u8> m_own, m_names, m_otherwise;
    xr_vector<std::pair<u32, u8>> m_types;
    ByName<Cut> m_cuts;
    ByName<xr_string> m_instead;

    template <typename Value>
    [[nodiscard]] static const std::pair<xr_string, Value>* closest(const ByName<Value>& list, pcstr sound);
    void read_rule(const CInifile& ini, pcstr section, const SoundMixTable& mix);
    void read_names(const CInifile& ini, pcstr section, ByName<u8>& list);
};
