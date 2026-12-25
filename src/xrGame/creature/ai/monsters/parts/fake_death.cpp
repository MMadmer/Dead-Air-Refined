// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/fake_death.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_movement_base.h"
#include "object/EntityCondition.h"
#include "base/Hit.h"
#include "creature/ai/monsters/anim_triple.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "object/Entity.h"
#include "object/entity_alive.h"

namespace
{
constexpr u32 lies_ms = 5000;
constexpr u32 recovers_ms = 2000;
} // namespace

void FakeDeath::load(pcstr section)
{
    m_times = 1 + u8(Random.randI(pSettings->r_u8(section, "FakeDeathCount")));
    m_health = pSettings->r_float(section, "StartFakeDeathHealthThreshold");
}

void FakeDeath::reload()
{
    for (size_t i = 0; i < m_falls.size(); ++i)
    {
        string32 falls, lies, rises;
        xr_sprintf(falls, "fake_death_%zu_0", i);
        xr_sprintf(lies, "fake_death_%zu_1", i);
        xr_sprintf(rises, "fake_death_%zu_2", i);
        body.com_man().ta_fill_data(m_falls[i], falls, lies, rises, TA_EXECUTE_ONCE, TA_DONT_SKIP_PREPARE);
    }
}

void FakeDeath::reinit()
{
    m_fell_at = 0;
    m_stood_up_at = 0;
    m_last_hit_frame = 0;
    m_times_left = m_times;
}

void FakeDeath::on_hit(const SHit& hit)
{
    if (!body.g_Alive())
        return;

    const float health = body.conditions().GetHealth();
    if (hit.hit_type == ALife::eHitTypeFireWound && Device.dwFrame != m_last_hit_frame &&
        !body.com_man().ta_is_active() && m_stood_up_at + recovers_ms < Device.dwTimeGlobal && health < m_health &&
        health < m_health - float(m_times - m_times_left) * m_health / m_times)
    {
        fall();
        m_fell_at = Device.dwTimeGlobal;
        if (m_times_left)
            --m_times_left;
    }
    m_last_hit_frame = Device.dwFrame;
}

void FakeDeath::update()
{
    if (!m_fell_at || m_fell_at + lies_ms >= Device.dwTimeGlobal)
        return;
    m_fell_at = 0;
    body.com_man().ta_pointbreak();
    m_stood_up_at = Device.dwTimeGlobal;
}

void FakeDeath::fall()
{
    body.com_man().ta_activate(Random.pick(m_falls));
    body.move().stop();
}

bool FakeDeath::fall_down()
{
    if (body.com_man().ta_is_active())
        return false;
    fall();
    return true;
}

void FakeDeath::stand_up()
{
    const auto lies = [this](const SAnimationTripleData& fall) { return body.com_man().ta_is_active(fall); };
    if (std::ranges::any_of(m_falls, lies))
        body.com_man().ta_pointbreak();
}
