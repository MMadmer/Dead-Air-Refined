////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_explosive_manager.h
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Agent explosive manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/danger_explosive.h"

class CExplosive;
class CGameObject;

class CAgentManager;
class CMemberOrder;

class CAgentExplosiveManager
{
public:
    using EXPLOSIVES = xr_vector<CDangerExplosive>;
    using TO_BE_DESTROYED = xr_vector<ObjectHandle>;

private:
    CAgentManager* m_object;
    EXPLOSIVES m_explosives;
    TO_BE_DESTROYED m_explosives_to_remove;

protected:
    IC CAgentManager& object() const;
    IC EXPLOSIVES& explosives();
    bool process_explosive(CMemberOrder& member);

public:
    IC CAgentExplosiveManager(CAgentManager* object);
    void register_explosive(const CExplosive* explosive, const CGameObject* game_object);
    void react_on_explosives();
    void update();
};

#include "creature/agent_explosive_manager_inline.h"
