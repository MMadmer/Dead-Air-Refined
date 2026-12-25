////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_explosive.h
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger explosive class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "object/GameObject.h"
#include "item/Explosive.h"
#include "xrEngine/ObjectRef.h"

class CExplosive;
class CGameObject;
class CAI_Stalker;

class CDangerExplosive
{
public:
    ObjectRef<const CExplosive> m_grenade;
    ObjectRef<const CGameObject> m_game_object;
    CAI_Stalker* m_reactor;
    u32 m_time;

public:
    IC CDangerExplosive(const CExplosive* grenade, const CGameObject* game_object, CAI_Stalker* reactor, u32 time);
    IC bool operator==(const CExplosive* grenade) const;
};

#include "creature/danger_explosive_inline.h"
