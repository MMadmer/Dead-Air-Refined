////////////////////////////////////////////////////////////////////////////
//	Module 		: restriction_space.h
//	Created 	: 30.08.2004
//  Modified 	: 30.08.2004
//	Author		: Dmitriy Iassenev
//	Description : Restriction space
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "xrCore/intrusive_ptr.h"
#include "xrEngine/device.h"

namespace RestrictionSpace
{
struct CTimeIntrusiveBase : public intrusive_base
{
    u32 m_last_time_dec;

    CTimeIntrusiveBase() noexcept : m_last_time_dec(0) {}

    template <typename T>
    void release(T*) noexcept
    {
        m_last_time_dec = Device.dwTimeGlobal;
    }

    using intrusive_base::release;
};

enum ERestrictorTypes : u32
{
    eDefaultRestrictorTypeNone = u8(0),
    eDefaultRestrictorTypeOut = u8(1),
    eDefaultRestrictorTypeIn = u8(2),
    eRestrictorTypeNone = u8(3),
    eRestrictorTypeIn = u8(4),
    eRestrictorTypeOut = u8(5),
};
} // namespace RestrictionSpace
