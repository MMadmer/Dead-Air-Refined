#include "StdAfx.h"

#include "creature/ai/monsters/controlled_entity.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/parts/mind_control.h"
#include "object/Entity.h"

const CBaseMonster& CControlledEntity::master() const { return m_control->master(); }

void CControlledEntity::take(MindControl& control)
{
    m_control = &control;
    m_own = {m_object.g_Team(), m_object.g_Squad(), m_object.g_Group()};
    m_object.ChangeTeam(master().g_Team(), master().g_Squad(), master().g_Group());
}

void CControlledEntity::free()
{
    m_object.ChangeTeam(m_own.team, m_own.squad, m_own.group);
    m_control = nullptr;
}

void CControlledEntity::on_die()
{
    if (!is_under_control())
        return;

    m_control->lose(m_object);
    m_control = nullptr;
}

void CControlledEntity::on_destroy()
{
    if (!is_under_control())
        return;

    m_control->lose(m_object);
    free();
}
