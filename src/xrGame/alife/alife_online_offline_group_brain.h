////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_online_offline_group_brain.h
//	Created 	: 25.10.2005
//  Modified 	: 25.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife Online Offline Group brain class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrAICore/Navigation/game_graph_space.h"

class CSE_ALifeOnlineOfflineGroup;
class CALifeMonsterMovementManager;
class CSE_ALifeSmartZone;
class NET_Packet;
struct OfflineLeg;

class CALifeOnlineOfflineGroupBrain
{
public:
    using object_type = CSE_ALifeOnlineOfflineGroup;
    using movement_manager_type = CALifeMonsterMovementManager;

private:
    object_type* m_object;
    movement_manager_type* m_movement_manager;
    // The group had no task at its last update.
    bool m_idle{};
    // A script leads it: it walks by its task, as it always did, and has a place in the schedule. Otherwise the life of the
    // world does, which says where it stands (offline_leg.h) and needs no pass over it.
    bool m_led_by_script{};
    // What the scripts answered last about the border of online.
    u32 m_borders_asked{};
    bool m_may_online{}, m_may_offline{};

    void ask_borders();

public:
    CALifeOnlineOfflineGroupBrain(object_type* object);
    virtual ~CALifeOnlineOfflineGroupBrain();

public:
    void on_location_change();
public:
    void update();

public:
    bool led_by_script() const { return m_led_by_script; }
    void led_by_script(bool led);
    // can_switch_online and can_switch_offline of the group: the flags of the object at once, the word of the scripts for a
    // second.
    bool may_go_online();
    bool may_go_offline();

public:
    IC object_type& object() const;
    IC movement_manager_type& movement() const;
    OfflineLeg leg() const;

private:
    OfflineLeg leg_of_life() const;
};

// Whether a script leads the squad of this id: the brain is the one that knows. False for an id of anything else.
bool IsLedByScript(u16 squad);

#include "alife/alife_online_offline_group_brain_inline.h"
