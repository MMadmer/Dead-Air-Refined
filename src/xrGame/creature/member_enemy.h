////////////////////////////////////////////////////////////////////////////
//	Module 		: member_enemy.h
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Member enemy
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/memory_space.h"
#include "object/entity_alive.h"
#include "xrEngine/ObjectRef.h"

class CMemberEnemy
{
public:
    using squad_mask_type = MemorySpace::squad_mask_type;
    using mask_type = _flags<squad_mask_type>;

public:
    ObjectRef<const CEntityAlive> m_object;
    mask_type m_mask;
    mask_type m_distribute_mask;
    float m_probability;
    Fvector m_enemy_position;
    u32 m_level_time;

public:
    IC CMemberEnemy(const CEntityAlive* object, squad_mask_type mask);
    IC bool operator==(const CEntityAlive* object) const;
    IC bool operator<(const CMemberEnemy& enemy) const;
};

#include "creature/member_enemy_inline.h"
