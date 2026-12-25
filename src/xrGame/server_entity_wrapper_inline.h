////////////////////////////////////////////////////////////////////////////
//	Module 		: server_entity_wrapper_inline.h
//	Created 	: 16.10.2004
//  Modified 	: 16.10.2004
//	Author		: Dmitriy Iassenev
//	Description : Server entity wrapper inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrServerEntities/xrServer_Object_Base.h"

IC CServerEntityWrapper::CServerEntityWrapper(CSE_Abstract* object) { m_object = object; }
IC CSE_Abstract& CServerEntityWrapper::object() const
{
    VERIFY(m_object);
    return (*m_object);
}
