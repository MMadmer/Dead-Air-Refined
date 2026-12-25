// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/pack_scenes.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_brain.h"
#include "creature/ai/monsters/monster_home.h"
#include "alife/alife_simulator.h"
#include "base/date_time.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "object/Level.h"
#include "creature/ai/monsters/control_com_defs.h"
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "object/GameObject.h"

namespace
{
struct SceneRow
{
    std::string_view name;
    pcstr motion;
};

constexpr SceneRow scene_rows[] = {
    {"sniff_ahead", "stand_idle_1"},
    {"sniff_up", "stand_idle_smelling_up_0"},
    {"sniff_down", "stand_idle_smelling_down_0"},
    {"sniff_around", "stand_idle_smelling_look_around_0"},
    {"dig", "stand_idle_dig_ground_0"},
    {"howl", "stand_idle_howl_0"},
    {"growl", "stand_growl_idle_0"},
    {"shake", "stand_idle_shake_0"},
    {"sit_down", "stand_sit_down_0"},
    {"sit", "sit_idle_0"},
    {"sit_scratch", "sit_idle_1"},
    {"sit_look_around", "sit_idle_2"},
    {"stand_up", "sit_stand_up_0"},
    {"lie_down", "sit_lie_down_0"},
    {"sit_up", "lie_to_sit_0"},
    {"eat", "stand_eat_0"},
    {"bark", "stand_threaten_0"},
};
static_assert(std::size(scene_rows) == PackScenes::Count);

constexpr u32 sniffed_at_least = 4; // places in a row
constexpr u32 night_begins = 21; // h
constexpr u32 night_ends = 6;

bool is_night()
{
    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;
    split_time(Level().GetGameTime(), year, month, day, hours, mins, secs, milisecs);
    return hours <= night_ends || hours >= night_begins;
}
} // namespace

PackScenes::PackScenes(CBaseMonster& body) : CreaturePart(body), m_sniffs_more(Random.randI(3)) {}

void PackScenes::load(pcstr section)
{
    const auto seconds = [section](pcstr key, u32 otherwise) {
        return 1000 * pSettings->read_if_exists<u32>(section, key, otherwise);
    };
    corpse_use_timeout = seconds("corpse_use_timeout", 5);
    min_sleep_time = seconds("min_sleep_time", 5);
    min_life_time = seconds("min_life_time", 10);
    drive_out_time = seconds("drive_out_time", 10);

    m_favourite_chance = pSettings->read_if_exists<u32>(section, "anim_factor", 50);

    m_min_move_dist = pSettings->read_if_exists<u32>(section, "min_move_dist", 5);
    m_max_move_dist = pSettings->read_if_exists<u32>(section, "max_move_dist", 7);
    if (m_max_move_dist < m_min_move_dist)
    {
        m_min_move_dist = 5;
        m_max_move_dist = 7;
    }

    for (size_t i = 0; i < m_motions.size(); ++i)
    {
        const xr_string key = xr_string("scene_").append(scene_rows[i].name);
        m_motions[i] = pSettings->read_if_exists<pcstr>(section, key.c_str(), scene_rows[i].motion);
    }
}

void PackScenes::reinit()
{
    m_ended = false;
    m_playing = false;
    m_begun = false;
    m_chosen = false;
    fed = false;
    state_to_resume = u32(-1);
    body.Home->set_move_dists(m_min_move_dist, m_max_move_dist);
}

void PackScenes::update_frame()
{
    if (!m_ended || !::detail::object_exists_in_alife_registry(body.ID()))
        return;
    m_ended = false;
    body.Brain->update();
}

void PackScenes::choose(Scene scene)
{
    m_chosen = true;
    m_begun = false;
    m_scene = scene;
}

PackScenes::Scene PackScenes::any() const
{
    if (m_favourite_chance > u32(Random.randI(100)))
        return is_night() ? Howl : Dig;
    return Scene(Random.randI(Dig));
}

void PackScenes::play()
{
    CControl_Com* const capturer = body.control().get_capturer(ControlCom::eControlAnimation);
    if (capturer && capturer->ced())
        return;

    IKinematicsAnimated* const model = smart_cast<IKinematicsAnimated*>(body.Visual());
    const MotionID motion = model->ID_Cycle_Safe(m_motions[m_scene].c_str());
    m_begun = true;
    if (!motion)
        return;
    m_playing = true;
    body.com_man().script_capture(ControlCom::eControlAnimation);
    model->PlayCycle(motion, TRUE, ended, this);
}

void PackScenes::ended(CBlend* blend)
{
    PackScenes& scenes = *static_cast<PackScenes*>(blend->CallbackParam);
    scenes.stop();
    scenes.m_begun = false;
}

void PackScenes::stop()
{
    m_playing = false;
    m_ended = true;
    body.com_man().script_release(ControlCom::eControlAnimation);
}

bool PackScenes::walks_on(bool far_away)
{
    if (far_away)
    {
        m_sniffed = not_sniffing;
        return true;
    }
    if (m_sniffed != not_sniffing && m_sniffed <= sniffed_at_least + m_sniffs_more)
    {
        ++m_sniffed;
        return false;
    }
    const bool walks = Random.randI(2) != 0;
    m_sniffed = walks ? 1 : not_sniffing;
    m_sniffs_more = Random.randI(3);
    return walks;
}
