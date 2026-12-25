////////////////////////////////////////////////////////////////////////////
//	Module 		: server_entity_wrapper.h
//	Created 	: 16.10.2004
//  Modified 	: 16.10.2004
//	Author		: Dmitriy Iassenev
//	Description : Server entity wrapper
////////////////////////////////////////////////////////////////////////////

#pragma once

class CSE_Abstract;

// The owner of a spawn point's entity.
class CServerEntityWrapper
{
private:
    CSE_Abstract* m_object;

public:
    IC explicit CServerEntityWrapper(CSE_Abstract* object);
    ~CServerEntityWrapper();
    IC CSE_Abstract& object() const;
};

#include "alife/server_entity_wrapper_inline.h"
