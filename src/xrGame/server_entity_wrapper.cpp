////////////////////////////////////////////////////////////////////////////
//  Module      : server_entity_wrapper.cpp
//  Created     : 16.10.2004
//  Modified    : 16.10.2004
//  Author      : Dmitriy Iassenev
//  Description : Server entity wrapper
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "server_entity_wrapper.h"
#include "xrServer_Objects.h"

CServerEntityWrapper::~CServerEntityWrapper() { F_entity_Destroy(m_object); }
