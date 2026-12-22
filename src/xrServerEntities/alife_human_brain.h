////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_human_brain.h
//	Created 	: 06.10.2005
//  Modified 	: 06.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife human brain class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife_monster_brain.h"

class CALifeHumanObjectHandler;
class CSE_ALifeHumanAbstract;

class CALifeHumanBrain : public CALifeMonsterBrain
{
private:
    using inherited = CALifeMonsterBrain;

public:
    using object_type = CSE_ALifeHumanAbstract;
    using object_handler_type = CALifeHumanObjectHandler;

private:
    object_type* m_object;
    object_handler_type* m_object_handler;

    // old not yet obsolete stuff
public:
    svector<char, 5> m_cpEquipmentPreferences;
    svector<char, 4> m_cpMainWeaponPreferences;

    // old, to be obsolete
public:
    u32 m_dwTotalMoney;

public:
    CALifeHumanBrain(object_type* object);
    ~CALifeHumanBrain() override;

public:
    void on_state_write(NET_Packet& packet);
    void on_state_read(NET_Packet& packet);

public:
    IC object_type& object() const;
    IC object_handler_type& objects() const;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CALifeMonsterBrain);
};

#include "alife_human_brain_inline.h"
