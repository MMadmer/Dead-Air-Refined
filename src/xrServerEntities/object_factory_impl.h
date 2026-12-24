////////////////////////////////////////////////////////////////////////////
//	Module 		: object_factory_impl.h
//	Created 	: 27.05.2004
//  Modified 	: 30.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Object factory implementation
////////////////////////////////////////////////////////////////////////////

#ifndef object_factory_implH
#define object_factory_implH

#pragma once

#include "Common/object_type_traits.h"

#include "object_factory.h"
#include "object_item_single.h"
#include "object_item_client_server.h"
#include "xrGame/GameObject.h"

// A class that overrides net_Relcase is told of destructions only when it says that it hears them.
template <typename Client>
consteval bool hears_what_it_is_told()
{
    if constexpr (std::is_base_of_v<CGameObject, Client>)
    {
        return std::is_same_v<decltype(&Client::net_Relcase), decltype(&CGameObject::net_Relcase)> ||
            !std::is_same_v<decltype(&Client::hears_farewells), decltype(&CGameObject::hears_farewells)>;
    }
    else
        return true;
}

template <typename _client_type, typename _server_type>
IC void CObjectFactory::add(const CLASS_ID& clsid, LPCSTR script_clsid)
{
    {
        using a = object_type_traits::is_base_and_derived<ClientObjectBaseClass, _client_type>;
        static_assert(a::value, "Client object must derive ClientObjectBaseClass");
        static_assert(hears_what_it_is_told<_client_type>(), "net_Relcase is overridden, hears_farewells is not");
    }
    {
        using a = object_type_traits::is_base_and_derived<ServerObjectBaseClass, _server_type>;
        static_assert(a::value, "Server object must derive ServerObjectBaseClass");
    }
    add(xr_new<CObjectItemClientServer<_client_type, _server_type>>(clsid, script_clsid));
}

template <typename _unknown_type>
IC void CObjectFactory::add(const CLASS_ID& clsid, LPCSTR script_clsid)
{
    {
        using a = object_type_traits::is_base_and_derived<ClientObjectBaseClass, _unknown_type>;
        using b = object_type_traits::is_base_and_derived<ServerObjectBaseClass, _unknown_type>;
        static_assert(a::value || b::value, "Class must derive ClientObjectBaseClass or ServerObjectBaseClass");
        static_assert(hears_what_it_is_told<_unknown_type>(), "net_Relcase is overridden, hears_farewells is not");
    }
    add(xr_new<CObjectItemSingle<_unknown_type,
        object_type_traits::is_base_and_derived<ClientObjectBaseClass, _unknown_type>::value>>(clsid, script_clsid));
}

#endif // object_factory_implH
