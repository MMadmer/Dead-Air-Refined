////////////////////////////////////////////////////////////////////////////
//	Module 		: agent_manager_actions.h
//	Created 	: 25.05.2004
//  Modified 	: 25.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Agent manager actions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_base.h"

class CAgentManager;

using CAgentManagerActionBase = CActionBase<CAgentManager>;

//////////////////////////////////////////////////////////////////////////
// CAgentManagerActionNoOrders
//////////////////////////////////////////////////////////////////////////

class CAgentManagerActionNoOrders : public CAgentManagerActionBase
{
protected:
    using inherited = CAgentManagerActionBase;

public:
    CAgentManagerActionNoOrders(CAgentManager* object, LPCSTR action_name = "");
    void finalize() override;
};

//////////////////////////////////////////////////////////////////////////
// CAgentManagerActionGatherItems
//////////////////////////////////////////////////////////////////////////

class CAgentManagerActionGatherItems : public CAgentManagerActionBase
{
protected:
    using inherited = CAgentManagerActionBase;

public:
    CAgentManagerActionGatherItems(CAgentManager* object, LPCSTR action_name = "");
};

//////////////////////////////////////////////////////////////////////////
// CAgentManagerActionKillEnemy
//////////////////////////////////////////////////////////////////////////

class CAgentManagerActionKillEnemy : public CAgentManagerActionBase
{
protected:
    using inherited = CAgentManagerActionBase;

public:
    CAgentManagerActionKillEnemy(CAgentManager* object, LPCSTR action_name = "");
    void initialize() override;
    void finalize() override;
    void execute() override;
};

//////////////////////////////////////////////////////////////////////////
// CAgentManagerActionReactOnDanger
//////////////////////////////////////////////////////////////////////////

class CAgentManagerActionReactOnDanger : public CAgentManagerActionBase
{
protected:
    using inherited = CAgentManagerActionBase;

public:
    CAgentManagerActionReactOnDanger(CAgentManager* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
};
