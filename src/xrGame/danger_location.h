////////////////////////////////////////////////////////////////////////////
//	Module 		: danger_location.h
//	Created 	: 24.05.2004
//  Modified 	: 14.01.2005
//	Author		: Dmitriy Iassenev
//	Description : Danger location
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "memory_space.h"
#include "xrEngine/Feel_Touch.h"

class CDangerLocation : public intrusive_base
{
public:
    using squad_mask_type = MemorySpace::squad_mask_type;
    using flags = _flags<squad_mask_type>;

public:
    u32 m_level_time;
    u32 m_interval;
    float m_radius;
    flags m_mask;

public:
    virtual ~CDangerLocation() = default;
    IC bool operator==(const Fvector& position) const;
    virtual bool useful() const;
    // Whether what makes the place dangerous is gone: it is no place any more.
    virtual bool lost() const { return false; }
    virtual const Fvector& position() const = 0;
    IC const flags& mask() const;
};

#include "danger_location_inline.h"
