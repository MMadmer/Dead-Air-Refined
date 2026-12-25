////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_object_location.h
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger object location
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "danger_location.h"
#include "GameObject.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/Feel_Touch.h"

class CDangerObjectLocation : public CDangerLocation
{
private:
    ObjectRef<const CGameObject> m_object;

public:
    IC CDangerObjectLocation(const CGameObject* object, u32 level_time, u32 interval, float radius,
        const squad_mask_type& mask = squad_mask_type(-1));
    const Fvector& position() const override;
    bool useful() const override;
    bool lost() const override { return m_object.lost(); }
};

#include "danger_object_location_inline.h"
