////////////////////////////////////////////////////////////////////////////
//	Module 		: script_zone.h
//	Created 	: 10.10.2003
//  Modified 	: 10.10.2003
//	Author		: Dmitriy Iassenev
//	Description : Script zone object
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "object/space_restrictor.h"
#include "object/GameObject.h"

class CSmartZone : public CSpaceRestrictor
{
public:
    bool register_schedule() const override { return true; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
