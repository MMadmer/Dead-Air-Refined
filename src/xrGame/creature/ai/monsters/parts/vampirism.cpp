// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/vampirism.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "player/Actor.h"
#include "object/EntityCondition.h"
#include "creature/sound_player.h"
#include "xrEngine/EffectorPP.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "item/CameraEffector.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"

namespace
{
constexpr float picture_time = 6.f; // s

enum VampireSound : u32
{
    GraspSound = MonsterSound::eMonsterSoundCustom | 0,
    SuckingSound = MonsterSound::eMonsterSoundCustom | 1,
    HitSound = MonsterSound::eMonsterSoundCustom | 2,
    // Scripts alone play these two.
    HuntSound = MonsterSound::eMonsterSoundCustom | 3,
    GrowlSound = MonsterSound::eMonsterSoundCustom | 5,
};

// Swells, throbs twice and fades.
class VampirePicture final : public CEffectorPP
{
    static constexpr float edge = 0.2f; // the share of the time it swells in, and fades in
    static constexpr float throbs = 2.f;

    const SPPInfo m_picture;
    const float m_time;

public:
    VampirePicture(const SPPInfo& picture, float time)
        : CEffectorPP(EEffectorPPType(eCEHit), time), m_picture(picture), m_time(time)
    {
    }

    bool Process(SPPInfo& pp) override
    {
        CEffectorPP::Process(pp);

        const float past = (m_time - fLifeTime) / m_time;
        float strength;
        if (past < edge)
            strength = 0.75f * past / edge;
        else if (past > 1.f - edge)
            strength = 0.75f * (1.f - past) / edge;
        else
            strength = 0.5f + 0.25f * _sin((past - edge) * (throbs * PI_MUL_2) + PI_DIV_2);

        clamp(strength, 0.01f, 1.f);
        pp.lerp(pp_identity, m_picture, strength);
        return true;
    }
};

int more_strikes() { return Random.randI(-1, 2); }
} // namespace

void Vampirism::load(pcstr section)
{
    m_picture = read_picture(pSettings->r_string(section, "vampire_effector"));

    m_thirst_speed = pSettings->r_float(section, "Vampire_Want_Speed");
    m_gain = pSettings->read_if_exists<float>(section, "Vampire_GainHealth", 0.5f);
    m_distance = pSettings->read_if_exists<float>(section, "Vampire_Distance", 1.f);
    m_strikes_wanted = pSettings->read_if_exists<u32>(section, "Vampire_Sufficient_Hits", 5);
    m_strikes_wanted_more = more_strikes();
}

void Vampirism::reload()
{
    add_sound("Sound_Vampire_Grasp", MonsterSound::eHighPriority + 4, MonsterSound::eBaseChannel, GraspSound);
    add_sound("Sound_Vampire_Sucking", MonsterSound::eHighPriority + 3, MonsterSound::eBaseChannel, SuckingSound);
    add_sound("Sound_Vampire_Hit", MonsterSound::eHighPriority + 2, MonsterSound::eBaseChannel, HitSound);
    add_sound("Sound_Vampire_StartHunt", MonsterSound::eHighPriority + 5, MonsterSound::eBaseChannel, HuntSound);
    add_sound("Sound_Growl", MonsterSound::eHighPriority + 6, MonsterSound::eBaseChannel, GrowlSound);
}

void Vampirism::reinit()
{
    m_prey.reinit();
    body.com_man().ta_fill_data(
        m_drinks, "vampire_0", "vampire_1", "vampire_2", TA_EXECUTE_LOOPED, TA_DONT_SKIP_PREPARE, 0);
    m_thirst = 0.f;
}

void Vampirism::update_frame()
{
    m_prey.frame_update();
    if (body.g_Alive())
        m_thirst = std::clamp(m_thirst + m_thirst_speed * body.client_update_fdelta(), 0.f, 1.f);
}

bool Vampirism::wants() const
{
    return int(m_strikes) >= int(m_strikes_wanted) + m_strikes_wanted_more && fsimilar(m_thirst, 1.f);
}

void Vampirism::seize()
{
    m_strikes = 0;
    m_strikes_wanted_more = more_strikes();
}

void Vampirism::show_picture() const
{
    if (Actor())
        Actor()->Cameras().AddPPEffector(xr_new<VampirePicture>(m_picture, picture_time));
}

void Vampirism::grasp()
{
    body.com_man().ta_activate(m_drinks);
    body.sound().play(GraspSound);
}

void Vampirism::suck() { body.sound().play(SuckingSound); }

void Vampirism::bite()
{
    body.com_man().ta_pointbreak();
    body.sound().play(HitSound);

    m_thirst = 0.f;
    body.conditions().SetHealth(std::min(body.conditions().GetHealth() + m_gain, body.conditions().GetMaxHealth()));
}
