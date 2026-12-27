////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_object_registry.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife object registry
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife/xrServer_Objects_ALife.h"

#include <array>
#include "base/alife_space.h"

class ServerEntityLoading;

enum class ESaveExtensionObjectType : u8
{
    Weapon,
    Actor,
    Helmet,
    Artefact,
    Count,
};

class CALifeObjectRegistry
{
public:
    using OBJECT_REGISTRY = xr_map<ALife::_OBJECT_ID, CSE_ALifeDynamicObject*>;

protected:
    OBJECT_REGISTRY m_objects;
    static constexpr size_t ObjectIndexSize =
        size_t(std::numeric_limits<ALife::_OBJECT_ID>::max()) + 1;
    static constexpr size_t SaveExtensionObjectWordCount =
        (ObjectIndexSize + std::numeric_limits<u64>::digits - 1) / std::numeric_limits<u64>::digits;
    static constexpr size_t SaveExtensionObjectTypeCount =
        static_cast<size_t>(ESaveExtensionObjectType::Count);
    std::array<CSE_ALifeDynamicObject*, ObjectIndexSize> m_objectIndex{};
    std::array<std::array<u64, SaveExtensionObjectWordCount>, SaveExtensionObjectTypeCount>
        m_saveExtensionObjectTypes{};

private:
    void index_save_extension_object(CSE_ALifeDynamicObject* object);

public:
    // The one object the stream stands before.
    static CSE_ALifeDynamicObject* get_object(IReader& file_stream);
    // An object of the records of a save, each once and in their order; null when it is left out.
    static CSE_ALifeDynamicObject* take_object(ServerEntityLoading& loading, u32 index);

public:
    CALifeObjectRegistry(LPCSTR section);
    virtual ~CALifeObjectRegistry();
    virtual void save(IWriter& memory_stream);
    // Answers how many of the saved objects it left out.
    u32 load(IReader& file_stream);
    // Destroys what is held by an object that is not here, with all it holds itself; answers how many there were.
    u32 remove_orphans();
    CSE_ALifeDynamicObject* next_save_extension_object(
        ESaveExtensionObjectType type, u32& nextObjectId) const;
    IC void add(CSE_ALifeDynamicObject* object);
    IC void remove(const ALife::_OBJECT_ID& id, bool no_assert = false);
    IC CSE_ALifeDynamicObject* object(const ALife::_OBJECT_ID& id, bool no_assert = false) const;
    // The same for whoever looks and changes nothing.
    const CSE_ALifeDynamicObject* peek(const ALife::_OBJECT_ID id) const { return m_objectIndex[id]; }
    IC const OBJECT_REGISTRY& objects() const;
    IC OBJECT_REGISTRY& objects();
};

#include "alife/alife_object_registry_inline.h"
