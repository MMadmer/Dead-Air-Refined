#include "StdAfx.h"
#include "zombie.h"
#include "zombie_brain.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "EntityCondition.h"
#include "ai/monsters/monster_velocity_space.h"

#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"

CZombie::CZombie()
{
    Brain.reset(xr_new<CZombieBrain>(this));

    CControlled::init_external(this);
}

CZombie::~CZombie() = default;
void CZombie::Load(LPCSTR section)
{
    inherited::Load(section);

    fake_death_count = 1 + u8(Random.randI(pSettings->r_u8(section, "FakeDeathCount")));
    health_death_threshold = pSettings->r_float(section, "StartFakeDeathHealthThreshold");

    PostLoad(section);
}

void CZombie::reinit()
{
    inherited::reinit();

    time_dead_start = 0;
    last_hit_frame = 0;
    time_resurrect = 0;
    fake_death_left = fake_death_count;

    active_triple_idx = u8(-1);
}

void CZombie::reload(LPCSTR section)
{
    inherited::reload(section);

    com_man().ta_fill_data(anim_triple_death[0], "fake_death_0_0", "fake_death_0_1", "fake_death_0_2", true, false);
    com_man().ta_fill_data(anim_triple_death[1], "fake_death_1_0", "fake_death_1_1", "fake_death_1_2", true, false);
    com_man().ta_fill_data(anim_triple_death[2], "fake_death_2_0", "fake_death_2_1", "fake_death_2_2", true, false);
    com_man().ta_fill_data(anim_triple_death[3], "fake_death_3_0", "fake_death_3_1", "fake_death_3_2", true, false);
}

bool CZombie::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return (FALSE);

    return (TRUE);
}

#define TIME_FAKE_DEATH 5000
#define TIME_RESURRECT_RESTORE 2000

void CZombie::Hit(SHit* pHDS)
{
    inherited::Hit(pHDS);

    if (!g_Alive())
        return;

    if ((pHDS->hit_type == ALife::eHitTypeFireWound) && (Device.dwFrame != last_hit_frame))
    {
        if (!com_man().ta_is_active() && (time_resurrect + TIME_RESURRECT_RESTORE < Device.dwTimeGlobal) &&
            (conditions().GetHealth() < health_death_threshold))
        {
            if (conditions().GetHealth() <
                (health_death_threshold -
                    float(fake_death_count - fake_death_left) * health_death_threshold / fake_death_count))
            {
                active_triple_idx = u8(Random.randI(FAKE_DEATH_TYPES_COUNT));
                com_man().ta_activate(anim_triple_death[active_triple_idx]);
                move().stop();
                time_dead_start = Device.dwTimeGlobal;

                if (fake_death_left == 0)
                    fake_death_left = 1;
                fake_death_left--;
            }
        }
    }

    last_hit_frame = Device.dwFrame;
}

void CZombie::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);

    if (time_dead_start != 0)
    {
        if (time_dead_start + TIME_FAKE_DEATH < Device.dwTimeGlobal)
        {
            time_dead_start = 0;

            com_man().ta_pointbreak();

            time_resurrect = Device.dwTimeGlobal;
        }
    }
}

bool CZombie::fake_death_fall_down()
{
    if (com_man().ta_is_active())
        return false;

    com_man().ta_activate(anim_triple_death[u8(Random.randI(FAKE_DEATH_TYPES_COUNT))]);
    move().stop();

    return true;
}

void CZombie::fake_death_stand_up()
{
    // check if state active
    bool active = false;
    for (u32 i = 0; i < FAKE_DEATH_TYPES_COUNT; i++)
    {
        if (com_man().ta_is_active(anim_triple_death[i]))
        {
            active = true;
            break;
        }
    }
    if (!active)
        return;

    com_man().ta_pointbreak();
}

#ifdef _DEBUG
void CZombie::debug_on_key(int key)
{
    switch (key)
    {
    case SDL_SCANCODE_MINUS: { fake_death_fall_down();
    }
    break;
    case SDL_SCANCODE_EQUALS: { fake_death_stand_up();
    }
    break;
    }
}
#endif
