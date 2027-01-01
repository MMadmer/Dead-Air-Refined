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
#include "creature/ai/monsters/monster_voice.h"
#include "xrCore/Tuning.h"

namespace
{
struct VampirismRules
{
    float gain, distance;
    u32 strikes_wanted;
    Ivector2 strikes_more;
    std::array<shared_str, 3> motions;
    void Read(const Tuning::Section& in)
    {
        in(gain, "gain");
        in(distance, "distance");
        in(strikes_wanted, "strikes_wanted");
        in(strikes_more, "strikes_more");
        in(motions, "motions");
    }
};
const Tuning::Table<VampirismRules> g_vampirism{"engine_vampirism"};

struct VampirePictureRules
{
    float time, edge, throbs, strength, throb, least;
    void Read(const Tuning::Section& in)
    {
        in(time, "time", 0.01f);
        in(edge, "edge", 0.001f, 0.5f);
        in(throbs, "throbs");
        in(strength, "strength");
        in(throb, "throb");
        in(least, "least");
    }
};
const Tuning::Table<VampirePictureRules> g_vampire_picture{"engine_vampirism_picture"};

enum VampireSound : u32
{
    GraspSound = MonsterSound::eMonsterSoundCustom | 0,
    SuckingSound = MonsterSound::eMonsterSoundCustom | 1,
    HitSound = MonsterSound::eMonsterSoundCustom | 2,
    // Scripts alone play these two.
    HuntSound = MonsterSound::eMonsterSoundCustom | 3,
    GrowlSound = MonsterSound::eMonsterSoundCustom | 5,
};

// Swells, throbs and fades.
class VampirePicture final : public CEffectorPP
{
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

        const VampirePictureRules& look = *g_vampire_picture;
        const float past = (m_time - fLifeTime) / m_time;
        float strength;
        if (past < look.edge)
            strength = (look.strength + look.throb) * past / look.edge;
        else if (past > 1.f - look.edge)
            strength = (look.strength + look.throb) * (1.f - past) / look.edge;
        else
            strength = look.strength + look.throb * _sin((past - look.edge) * (look.throbs * PI_MUL_2) + PI_DIV_2);

        clamp(strength, look.least, 1.f);
        pp.lerp(pp_identity, m_picture, strength);
        return true;
    }
};

int more_strikes() { return Random.randI(g_vampirism->strikes_more.x, g_vampirism->strikes_more.y); }
} // namespace

void Vampirism::load(pcstr section)
{
    m_picture = read_picture(pSettings->r_string(section, "vampire_effector"));

    m_thirst_speed = pSettings->r_float(section, "Vampire_Want_Speed");
    m_gain = pSettings->read_if_exists<float>(section, "Vampire_GainHealth", g_vampirism->gain);
    m_distance = pSettings->read_if_exists<float>(section, "Vampire_Distance", g_vampirism->distance);
    m_strikes_wanted = pSettings->read_if_exists<u32>(section, "Vampire_Sufficient_Hits", g_vampirism->strikes_wanted);
    m_strikes_wanted_more = more_strikes();
}

void Vampirism::reload()
{
    add_sound("Sound_Vampire_Grasp", g_monster_voice->vampire_grasp, MonsterSound::eBaseChannel, GraspSound);
    add_sound("Sound_Vampire_Sucking", g_monster_voice->vampire_sucking, MonsterSound::eBaseChannel, SuckingSound);
    add_sound("Sound_Vampire_Hit", g_monster_voice->vampire_hit, MonsterSound::eBaseChannel, HitSound);
    add_sound("Sound_Vampire_StartHunt", g_monster_voice->vampire_hunt, MonsterSound::eBaseChannel, HuntSound);
    add_sound("Sound_Growl", g_monster_voice->growl, MonsterSound::eBaseChannel, GrowlSound);
}

void Vampirism::reinit()
{
    m_prey.reinit();
    const auto& [seizes, drinks, lets_go] = g_vampirism->motions;
    body.com_man().ta_fill_data(m_drinks, seizes.c_str(), drinks.c_str(), lets_go.c_str(), TA_EXECUTE_LOOPED,
        TA_DONT_SKIP_PREPARE, 0);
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
        Actor()->Cameras().AddPPEffector(xr_new<VampirePicture>(m_picture, g_vampire_picture->time));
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
