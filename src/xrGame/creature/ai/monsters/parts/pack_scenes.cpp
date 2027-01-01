// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/pack_scenes.h"
#include "creature/ai/monsters/parts/pack_life.h"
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
constexpr pcstr scene_names[] = {
    "sniff_ahead",
    "sniff_up",
    "sniff_down",
    "sniff_around",
    "dig",
    "howl",
    "growl",
    "shake",
    "sit_down",
    "sit",
    "sit_scratch",
    "sit_look_around",
    "stand_up",
    "lie_down",
    "sit_up",
    "eat",
    "bark",
};
static_assert(std::size(scene_names) == PackScenes::Count);

struct SceneMotions
{
    std::array<shared_str, PackScenes::Count> of;
    void Read(const Tuning::Section& in)
    {
        for (size_t i = 0; i < of.size(); ++i)
            in(of[i], scene_names[i]);
    }
};
const Tuning::Table<SceneMotions> g_scene_motions{"engine_pack_life_motions"};

bool is_night()
{
    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;
    split_time(Level().GetGameTime(), year, month, day, hours, mins, secs, milisecs);
    return hours <= g_pack_life->night_ends || hours >= g_pack_life->night_begins;
}
} // namespace

PackScenes::PackScenes(CBaseMonster& body)
    : CreaturePart(body), m_sniffs_more(Random.randI(g_pack_life->sniffs_more))
{
}

void PackScenes::load(pcstr section)
{
    const auto seconds = [section](pcstr key, u32 otherwise) {
        return 1000 * pSettings->read_if_exists<u32>(section, key, otherwise);
    };
    corpse_use_timeout = seconds("corpse_use_timeout", g_pack_life->corpse_use_timeout);
    min_sleep_time = seconds("min_sleep_time", g_pack_life->min_sleep_time);
    min_life_time = seconds("min_life_time", g_pack_life->min_life_time);
    drive_out_time = seconds("drive_out_time", g_pack_life->drive_out_time);

    m_favourite_chance = pSettings->read_if_exists<u32>(section, "anim_factor", g_pack_life->favourite_chance);

    const Ivector2& usual = g_pack_life->move_dist;
    m_min_move_dist = pSettings->read_if_exists<u32>(section, "min_move_dist", u32(usual.x));
    m_max_move_dist = pSettings->read_if_exists<u32>(section, "max_move_dist", u32(usual.y));
    if (m_max_move_dist < m_min_move_dist)
    {
        m_min_move_dist = u32(usual.x);
        m_max_move_dist = u32(usual.y);
    }

    for (size_t i = 0; i < m_motions.size(); ++i)
    {
        const xr_string key = xr_string("scene_").append(scene_names[i]);
        m_motions[i] = pSettings->read_if_exists<pcstr>(section, key.c_str(), g_scene_motions->of[i].c_str());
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
    if (m_sniffed != not_sniffing && m_sniffed <= g_pack_life->sniffed_at_least + m_sniffs_more)
    {
        ++m_sniffed;
        return false;
    }
    const bool walks = Random.randI(2) != 0;
    m_sniffed = walks ? 1 : not_sniffing;
    m_sniffs_more = Random.randI(g_pack_life->sniffs_more);
    return walks;
}
