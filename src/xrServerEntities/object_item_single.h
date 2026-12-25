////////////////////////////////////////////////////////////////////////////
//	Module 		: object_item_single.h
//	Created 	: 27.05.2004
//  Modified 	: 30.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Object item client or server class
////////////////////////////////////////////////////////////////////////////

#ifndef object_item_singleH
#define object_item_singleH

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

template <typename _unknown_type, bool _client_type>
class CObjectItemSingle : public CObjectItemAbstract
{
protected:
    using inherited = CObjectItemAbstract;
    using SERVER_TYPE = _unknown_type;

public:
    IC CObjectItemSingle(const CLASS_ID& clsid, LPCSTR script_clsid);
    ObjectFactory::ClientObjectBaseClass* client_object() const override;
    ObjectFactory::ServerObjectBaseClass* server_object(LPCSTR section) const override;
};

template <typename _unknown_type>
class CObjectItemSingle<_unknown_type, true> : public CObjectItemAbstract
{
protected:
    using inherited = CObjectItemAbstract;
    using CLIENT_TYPE = _unknown_type;

public:
    IC CObjectItemSingle(const CLASS_ID& clsid, LPCSTR script_clsid);
    ObjectFactory::ClientObjectBaseClass* client_object() const override;
    ObjectFactory::ServerObjectBaseClass* server_object(LPCSTR section) const override;
};

#include "object_item_single_inline.h"

#endif
