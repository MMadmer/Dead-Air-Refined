////////////////////////////////////////////////////////////////////////////
//	Module 		: object_item_client_server.h
//	Created 	: 27.05.2004
//  Modified 	: 30.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Object item client and server class
////////////////////////////////////////////////////////////////////////////

#ifndef object_item_client_serverH
#define object_item_client_serverH

#pragma once

#include "xrServerEntities/object_factory_space.h"
#include "xrServerEntities/object_item_abstract.h"

#include "xrServerEntities/object_factory_space.h"
#include "xrServerEntities/object_item_abstract.h"

#include "xrServerEntities/object_factory_space.h"
#include "xrServerEntities/object_item_abstract.h"

#include "xrServerEntities/object_factory_space.h"
#include "xrServerEntities/object_item_abstract.h"

#include "xrServerEntities/object_factory_space.h"
#include "xrServerEntities/object_item_abstract.h"

#include "xrServerEntities/object_factory_space.h"
#include "xrServerEntities/object_item_abstract.h"

#include "object_factory_space.h"
#include "object_item_abstract.h"
#include "object_factory.h"

template <typename _client_type, typename _server_type>
class CObjectItemClientServer : public CObjectItemAbstract
{
protected:
    using inherited = CObjectItemAbstract;
    using CLIENT_TYPE = _client_type;
    using SERVER_TYPE = _server_type;

public:
    IC CObjectItemClientServer(const CLASS_ID& clsid, LPCSTR script_clsid);
    ObjectFactory::ClientObjectBaseClass* client_object() const override;
    ObjectFactory::ServerObjectBaseClass* server_object(LPCSTR section) const override;
};

// A class id whose class is gone: it keeps its name and its place among the ids, and creates nothing.
class CObjectItemRetired final : public CObjectItemAbstract
{
public:
    using CObjectItemAbstract::CObjectItemAbstract;
    ObjectFactory::ClientObjectBaseClass* client_object() const override { return nullptr; }
    ObjectFactory::ServerObjectBaseClass* server_object(LPCSTR) const override { return nullptr; }
};

#include "object_item_client_server_inline.h"

#endif
