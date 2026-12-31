////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_switch_manager.h
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator switch manager
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "alife/alife_simulator_base.h"
#include "base/alife_space.h"

class CSE_ALifeDynamicObject;
class xrServer;

class CALifeSwitchManager : public CALifeSimulatorBase
{
protected:
    using inherited = CALifeSimulatorBase;
    using OBJECT_VECTOR = ALife::OBJECT_VECTOR;

protected:
    float m_switch_distance;
    float m_switch_factor;
    float m_online_distance;
    float m_offline_distance;

private:
    // IDs of redundant objects found during the level registry traversal; released after it,
    // because the recursive release would free objects the traversal still has to visit.
    OBJECT_VECTOR m_pending_release;

protected:
    bool synchronize_location(CSE_ALifeDynamicObject* object);
    void flush_pending_release();

public:
    void try_switch_online(CSE_ALifeDynamicObject* object);
    void try_switch_offline(CSE_ALifeDynamicObject* object);
    void switch_online(CSE_ALifeDynamicObject* object);
    void switch_offline(CSE_ALifeDynamicObject* object);
    // Whoever goes off the level or comes to it does so with everything he holds, however deep.
    void remove_online(CSE_ALifeDynamicObject* object, bool update_registries = true);
    void add_online(CSE_ALifeDynamicObject* object, bool update_registries = true);

public:
    IC CALifeSwitchManager(xrServer* server, LPCSTR section);
    virtual ~CALifeSwitchManager();
    void switch_object(CSE_ALifeDynamicObject* object);
    IC float online_distance() const noexcept;
    IC float offline_distance() const noexcept;
    IC float switch_distance() const noexcept;
    IC void set_switch_distance(float switch_distance) noexcept;
    IC void set_switch_factor(float switch_factor) noexcept;
};

#include "alife/alife_switch_manager_inline.h"
