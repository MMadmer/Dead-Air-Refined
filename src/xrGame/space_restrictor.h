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

private:
    enum
    {
        PLANE_COUNT = 6,
    };

private:
    using CPlanesArray = Fplane[PLANE_COUNT];

private:
    struct CPlanes
    {
        CPlanesArray m_planes;
    };

private:
    using SPHERES = xr_vector<Fsphere>;
    using BOXES = xr_vector<CPlanes>;

private:
    mutable SPHERES m_spheres;
    mutable BOXES m_boxes;
    mutable Fsphere m_selfbounds;
    mutable bool m_actuality;

public:
    u8 m_space_restrictor_type;

private:
    IC void actual(bool value) const;
    void prepare() const;
    bool prepared_inside(const Fsphere& sphere) const;

public:
    IC CSpaceRestrictor();
    virtual ~CSpaceRestrictor();
    virtual bool net_Spawn(CSE_Abstract* data);
    virtual void net_Destroy();
    bool inside(const Fsphere& sphere) const;
    virtual void Center(Fvector& C) const;
    virtual float Radius() const;
    virtual bool UsedAI_Locations();
    virtual void spatial_move();
    IC bool actual() const;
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
