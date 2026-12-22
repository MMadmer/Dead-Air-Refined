////////////////////////////////////////////////////////////////////////////
//	Module 		: squad_hierarchy_holder.h
//	Created 	: 12.11.2001
//  Modified 	: 03.09.2004
//	Author		: Dmitriy Iassenev, Oles Shishkovtsov, Aleksandr Maksimchuk
//	Description : Squad hierarchy holder
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "seniority_hierarchy_space.h"

class CGroupHierarchyHolder;
class CEntity;
class CTeamHierarchyHolder;

namespace SquadHierarchyHolder
{
using GROUP_REGISTRY = xr_vector<CGroupHierarchyHolder*>;
}

class CSquadHierarchyHolder
{
private:
    enum
    {
        max_group_count = 32
    };

private:
    using GROUP_REGISTRY = SquadHierarchyHolder::GROUP_REGISTRY;

private:
    CTeamHierarchyHolder* m_team;
    mutable GROUP_REGISTRY m_groups;

private:
    CEntity* m_leader;

public:
    IC CSquadHierarchyHolder(CTeamHierarchyHolder* team);
    virtual ~CSquadHierarchyHolder();
    CGroupHierarchyHolder& group(u32 group_id) const;
    IC CTeamHierarchyHolder& team() const;
    IC const GROUP_REGISTRY& groups() const;

public:
    IC void leader(CEntity* leader);
    IC CEntity* leader() const;
    void update_leader();
};

#include "squad_hierarchy_holder_inline.h"
