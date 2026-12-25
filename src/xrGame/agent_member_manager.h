////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_member_manager.h
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Agent member manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "member_order.h"
#include "memory_space.h"
#include "xrServerEntities/alife_space.h"
#include "xrEngine/Feel_Touch.h"

class CAI_Stalker;

class CAgentManager;
class CEntity;

class CAgentMemberManager
{
public:
    using MEMBER_STORAGE = xr_vector<CMemberOrder*>;
    using iterator = MEMBER_STORAGE::iterator;
    using const_iterator = MEMBER_STORAGE::const_iterator;
    using squad_mask_type = MemorySpace::squad_mask_type;

private:
    CAgentManager* m_object;
    MEMBER_STORAGE m_members;
    MEMBER_STORAGE m_combat_members;
    bool m_actuality;
    squad_mask_type m_combat_mask;
    u32 m_last_throw_time;
    u32 m_throw_time_interval;

protected:
    IC CAgentManager& object() const;

public:
    IC CAgentMemberManager(CAgentManager* object);
    virtual ~CAgentMemberManager();
    void update();
    void add(CEntity* member);
    void remove(CEntity* member);
    IC CMemberOrder& member(const CAI_Stalker* object);
    CMemberOrder* get_member(const ALife::_OBJECT_ID& id);
    IC const MEMBER_STORAGE& members() const;
    IC MEMBER_STORAGE& members();
    IC squad_mask_type mask(const CAI_Stalker* object) const;
    squad_mask_type mask(const ALife::_OBJECT_ID& id) const;
    IC bool group_behaviour() const;
    IC iterator member(squad_mask_type mask);
    void register_in_combat(const CAI_Stalker* object);
    void unregister_in_combat(const CAI_Stalker* object);
    bool registered_in_combat(const CAI_Stalker* object) const;
    IC const squad_mask_type& combat_mask() const;
    squad_mask_type non_combat_members_mask() const;
    MEMBER_STORAGE& combat_members();
    u32 in_detour() const;
    bool can_detour() const;
    bool cover_detouring() const;
    // The same questions asked by one member: its role and what it was told or saw decide (tactics roles).
    bool can_detour(const CAI_Stalker& member) const;
    bool cover_detouring(const CAI_Stalker& member) const;
    bool can_cry_noninfo_phrase() const;
    bool can_throw_grenade(const Fvector& location) const;
    void on_throw_completed();
    IC const u32& throw_time_interval() const;
    IC void throw_time_interval(const u32& value);
};

#include "agent_member_manager_inline.h"
