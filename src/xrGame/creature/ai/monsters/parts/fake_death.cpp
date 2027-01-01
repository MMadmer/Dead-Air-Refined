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
#include "xrCore/Tuning.h"

namespace
{
struct FakeDeathRules
{
    u32 lies, recovers;
    std::array<shared_str, FakeDeath::ways> falls, lying, rises;
    void Read(const Tuning::Section& in)
    {
        in(lies, "lies");
        in(recovers, "recovers");
        in(falls, "falls");
        in(lying, "lying");
        in(rises, "rises");
    }
};
const Tuning::Table<FakeDeathRules> g_fake_death{"engine_fake_death"};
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
        body.com_man().ta_fill_data(m_falls[i], g_fake_death->falls[i].c_str(), g_fake_death->lying[i].c_str(),
            g_fake_death->rises[i].c_str(), TA_EXECUTE_ONCE, TA_DONT_SKIP_PREPARE);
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
        !body.com_man().ta_is_active() && m_stood_up_at + g_fake_death->recovers < Device.dwTimeGlobal &&
        health < m_health &&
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
    if (!m_fell_at || m_fell_at + g_fake_death->lies >= Device.dwTimeGlobal)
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
