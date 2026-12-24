////////////////////////////////////////////////////////////////////////////
//	Module 		: space_restrictor.h
//	Created 	: 17.08.2004
//  Modified 	: 17.08.2004
//	Author		: Dmitriy Iassenev
//	Description : Space restrictor
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "GameObject.h"
#include "restriction_space.h"

class CSpaceRestrictor : public CGameObject
{
private:
    using inherited = CGameObject;

public:
    u8 m_space_restrictor_type;

public:
    IC CSpaceRestrictor();
    virtual ~CSpaceRestrictor();
    virtual bool net_Spawn(CSE_Abstract* data);
    virtual void net_Destroy();
    // The sphere is of the world. Any thread may ask.
    bool inside(const Fsphere& sphere) const;
    virtual void Center(Fvector& C) const;
    virtual float Radius() const;
    virtual bool UsedAI_Locations();
    virtual CSpaceRestrictor* cast_restrictor() { return this; }
    virtual bool register_schedule() const { return false; }
    IC RestrictionSpace::ERestrictorTypes restrictor_type() const;

public:
#ifdef DEBUG
    virtual void OnRender();
#endif

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

#include "space_restrictor_inline.h"
