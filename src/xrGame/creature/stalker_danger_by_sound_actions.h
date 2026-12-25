////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_danger_by_sound_actions.h
//	Created 	: 31.05.2005
//  Modified 	: 31.05.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker danger by sound actions classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/stalker_combat_action_base.h"

class CAI_Stalker;

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDangerBySoundTakeCover
//////////////////////////////////////////////////////////////////////////

class CStalkerActionDangerBySoundTakeCover : public CStalkerActionCombatBase
{
protected:
    using inherited = CStalkerActionCombatBase;

public:
    CStalkerActionDangerBySoundTakeCover(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
    void finalize() override;
};
