////////////////////////////////////////////////////////////////////////////
//	Module 		: object_factory.h
//	Created 	: 27.05.2004
//  Modified 	: 27.05.2004
//	Author		: Dmitriy Iassenev
//	Description : Object factory
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrEngine/editor_base.h"

#include "base/object_item_abstract.h"
#include "base/object_factory_spawner.h"
#include "base/object_factory_space.h"

class CObjectFactory
    : public xray::editor::ide_tool
{
public:
    using ClientObjectBaseClass = ObjectFactory::ClientObjectBaseClass;
    using ServerObjectBaseClass = ObjectFactory::ServerObjectBaseClass;

protected:
    struct CObjectItemPredicate
    {
        IC bool operator()(const CObjectItemAbstract* item1, const CObjectItemAbstract* item2) const;
        IC bool operator()(const CObjectItemAbstract* item, const CLASS_ID& clsid) const;
    };

    struct CObjectItemPredicateCLSID
    {
        CLASS_ID m_clsid;

        IC CObjectItemPredicateCLSID(const CLASS_ID& clsid);
        IC bool operator()(const CObjectItemAbstract* item) const;
    };

    struct CObjectItemPredicateScript
    {
        shared_str m_script_clsid_name;

        IC CObjectItemPredicateScript(const shared_str& script_clsid_name);
        IC bool operator()(const CObjectItemAbstract* item) const;
    };

public:
    using OBJECT_ITEM_STORAGE = xr_vector<CObjectItemAbstract*>;
    using iterator = OBJECT_ITEM_STORAGE::iterator;
    using const_iterator = OBJECT_ITEM_STORAGE::const_iterator;

protected:
    mutable OBJECT_ITEM_STORAGE m_clsids;
    mutable bool m_actual;

protected:
    void register_classes();
    IC void add(CObjectItemAbstract* item);
    IC const OBJECT_ITEM_STORAGE& clsids() const;
    IC void actualize() const;

    template <typename _unknown_type>
    IC void add(const CLASS_ID& clsid, LPCSTR script_clsid);

    template <typename _client_type, typename _server_type>
    IC void add(const CLASS_ID& clsid, LPCSTR script_clsid);

    // Null when the class is not registered.
    IC const CObjectItemAbstract* item(const CLASS_ID& clsid) const;

public:
    CObjectFactory();
    virtual ~CObjectFactory();
    void init();

    // Null for a class that is not registered. An entity the caller cannot do without (no_assert is false) ends the game
    // instead, with the section and the class named.
    inline ClientObjectBaseClass* client_object(const CLASS_ID& clsid) const;
    inline ServerObjectBaseClass* server_object(const CLASS_ID& clsid, LPCSTR section, bool no_assert = false) const;

    // The number scripts know the class by, -1 for one that is not registered.
    IC int script_clsid(const CLASS_ID& clsid) const;
    void register_script() const;
    void register_script_class(LPCSTR client_class, LPCSTR server_class, LPCSTR clsid, LPCSTR script_clsid);
    void register_script_class(LPCSTR unknown_class, LPCSTR clsid, LPCSTR script_clsid);
    void register_script_classes();

public:
    void on_tool_frame() override;
    void init_spawn_data();

private:
    pcstr tool_name() const override { return "Spawner"; }

    static constexpr auto CATEGORIES_COUNT = static_cast<size_t>(xray::SpawnCategory::CategoriesCount);

    std::array<CInifile::Root, CATEGORIES_COUNT> m_spawner_sections;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

extern CObjectFactory* g_object_factory;

IC const CObjectFactory& object_factory();

#include "base/object_factory_inline.h"
