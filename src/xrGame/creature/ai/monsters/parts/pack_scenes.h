// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a beast of a pack spends its time: it sits down, lies, sniffs about, digs, howls. Its states choose a scene
// (group_states/), and the scene is played whole. The section may name the motion of each: scene_howl = <motion>.
#pragma once

#include "creature/ai/monsters/creature_part.h"

#include <array>

class CBaseMonster;

class CBlend;

class PackScenes final : public CreaturePart
{
public:
    enum Scene : u32
    {
        SniffAhead,
        SniffUp,
        SniffDown,
        SniffAround,
        Dig,
        Howl,
        Growl,
        Shake,
        SitDown,
        Sit,
        SitScratch,
        SitLookAround,
        StandUp,
        LieDown,
        SitUp,
        Eat,
        Bark,
        Count
    };

    explicit PackScenes(CBaseMonster& body);

    void load(pcstr section) override;
    void reinit() override;
    void update_frame() override;

    void choose(Scene scene);
    // Chosen and not yet taken up by a state.
    [[nodiscard]] bool chosen() const { return m_chosen; }
    void take_up() { m_chosen = false; }

    [[nodiscard]] Scene scene() const { return m_scene; }
    // One to pass the time with; the last of them more often than the others.
    [[nodiscard]] Scene any() const;

    void play();
    void stop();
    [[nodiscard]] bool playing() const { return m_playing; }
    [[nodiscard]] bool begun() const { return m_begun; }

    // Whether it walks to the next place or sniffs its way there.
    bool walks_on(bool far_away);

    bool fed{}; // since it last rested
    u32 state_to_resume{};

    // ms
    u32 corpse_use_timeout{};
    u32 min_sleep_time{};
    u32 min_life_time{};
    u32 drive_out_time{};

private:
    static constexpr u32 not_sniffing = u32(-1);

    std::array<shared_str, Count> m_motions;
    Scene m_scene{};
    bool m_chosen{};
    bool m_begun{};
    bool m_playing{};
    bool m_ended{};

    u32 m_favourite_chance{}; // per cent
    u32 m_min_move_dist{};
    u32 m_max_move_dist{};
    u32 m_sniffed{not_sniffing}; // places in a row
    u32 m_sniffs_more;

    static void ended(CBlend* blend);
};
