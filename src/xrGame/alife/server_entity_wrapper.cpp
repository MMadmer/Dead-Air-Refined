////////////////////////////////////////////////////////////////////////////
//  Module      : server_entity_wrapper.cpp
//  Created     : 16.10.2004
//  Modified    : 16.10.2004
//  Author      : Dmitriy Iassenev
//  Description : Server entity wrapper
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/server_entity_wrapper.h"
#include "base/xrServer_Space.h"

CServerEntityWrapper::~CServerEntityWrapper() { F_entity_Destroy(m_object); }
