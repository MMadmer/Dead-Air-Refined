////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_object_registry.cpp
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife object registry
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_object_snapshot.h"
#include "alife/server_entity_loading.h"
#include "alife/xms_game.h"
#include "xrCore/XMS/xms_core.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"

#include <bit>
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "base/xrServer_Space.h"

CALifeObjectRegistry::CALifeObjectRegistry(LPCSTR section) {}
CALifeObjectRegistry::~CALifeObjectRegistry()
{
    OBJECT_REGISTRY::iterator const B = m_objects.begin();
    OBJECT_REGISTRY::iterator I = B;
    OBJECT_REGISTRY::iterator const E = m_objects.end();
    for (; I != E; ++I)
        (*I).second->on_unregister();

    for (I = B; I != E; ++I)
        xr_delete((*I).second);
}

void CALifeObjectRegistry::save(IWriter& memory_stream) { ALifeObjectSnapshot(*this).write(memory_stream); }

void CALifeObjectRegistry::index_save_extension_object(CSE_ALifeDynamicObject* object)
{
    ESaveExtensionObjectType type = ESaveExtensionObjectType::Count;
    if (smart_cast<CSE_ALifeItemWeapon*>(object))
        type = ESaveExtensionObjectType::Weapon;
    else if (smart_cast<CSE_ALifeCreatureActor*>(object))
        type = ESaveExtensionObjectType::Actor;
    else if (smart_cast<CSE_ALifeItemHelmet*>(object))
        type = ESaveExtensionObjectType::Helmet;
    else if (smart_cast<CSE_ALifeItemArtefact*>(object))
        type = ESaveExtensionObjectType::Artefact;

    constexpr size_t bitsPerWord = std::numeric_limits<u64>::digits;
    const size_t typeWord = object->ID / bitsPerWord;
    const u64 typeBit = u64{1} << (object->ID % bitsPerWord);
    for (auto& typeWords : m_saveExtensionObjectTypes)
        typeWords[typeWord] &= ~typeBit;

    if (type != ESaveExtensionObjectType::Count)
        m_saveExtensionObjectTypes[static_cast<size_t>(type)][typeWord] |= typeBit;
}

CSE_ALifeDynamicObject* CALifeObjectRegistry::next_save_extension_object(
    ESaveExtensionObjectType type, u32& nextObjectId) const
{
    const size_t typeIndex = static_cast<size_t>(type);
    if (typeIndex >= m_saveExtensionObjectTypes.size())
        return nullptr;

    constexpr u32 bitsPerWord = std::numeric_limits<u64>::digits;
    const auto& typeWords = m_saveExtensionObjectTypes[typeIndex];
    while (nextObjectId < std::numeric_limits<ALife::_OBJECT_ID>::max())
    {
        const size_t typeWord = nextObjectId / bitsPerWord;
        const u32 bitOffset = nextObjectId % bitsPerWord;
        const u64 candidates = typeWords[typeWord] & (~u64{0} << bitOffset);
        if (!candidates)
        {
            nextObjectId = static_cast<u32>((typeWord + 1) * bitsPerWord);
            continue;
        }

        const ALife::_OBJECT_ID objectId = static_cast<ALife::_OBJECT_ID>(
            typeWord * bitsPerWord + std::countr_zero(candidates));
        nextObjectId = static_cast<u32>(objectId) + 1;
        if (CSE_ALifeDynamicObject* object = m_objectIndex[objectId])
            return object;
    }
    return nullptr;
}

namespace
{
// Why an object's record reads past its end, for its line: a module changed its section's class, so the save (made
// without the module) wrote it by the class the game gives the section.
xr_string why_another_class(const shared_str& section)
{
    const shared_str before = XMS::ClassBeforeModules(section);
    if (!before)
        return "the class its section has now is not the one it was saved by";
    const XMS::Module* m = XMS::ModuleOfSection(section);
    return make_string("it was saved as %s, the class the game gives [%s]; module [%s] makes it %s", before.c_str(),
        section.c_str(), m ? m->id.c_str() : "?", pSettings->r_string(section, "class")).c_str();
}
} // namespace

CSE_ALifeDynamicObject* CALifeObjectRegistry::take_object(ServerEntityLoading& loading, const u32 index)
{
    using Fit = ServerEntityLoading::Fit;
    CSE_Abstract* entity = loading.take(index);
    const shared_str& section = loading.section(index);
    if (!entity)
    {
        // XMS: an object whose section vanished (its module was removed) is skipped instead of killing the load.
        // (A record without a section is damaged, which has been said.)
        if (section.size())
            XmsGame::NoteSkippedObject(section.c_str());
        return nullptr;
    }

    // A record its class reads past the end of was written by another class: the save was made while the section had
    // another class (a module that changes the class of a section of the game, enabled after the save; a mod's config).
    // Its spawn data is the object as the game describes it - place, owner, condition, a weapon's ammo, addons and
    // state, the STATE every class of a kind shares -, so the object is made from that alone, its live state (a
    // physics pose, a weapon's zoom and fire mode, a shotgun's cartridge list) at its class's defaults.
    if (const Fit fit = loading.fit(index); fit != Fit::Whole)
    {
        const xr_string why = why_another_class(section);
        const u16 id = entity->ID;
        F_entity_Destroy(entity);
        if (fit == Fit::Nothing)
        {
            // Not even its spawn data is the class's: nothing of it can be told, it stays out of the world.
            Msg("! Saved object [%u] of [%s] is left out: its spawn data is not its class's (%s)", id, section.c_str(),
                why.c_str());
            return nullptr;
        }
        Msg("! Saved object [%u] of [%s]: its saved state is not its class's (%s); it is made from its spawn data", id,
            section.c_str(), why.c_str());
        entity = loading.make_from_spawn_data(index);
    }

    CSE_ALifeDynamicObject* object = smart_cast<CSE_ALifeDynamicObject*>(entity);
    if (!object)
    {
        Msg("! Saved object [%u] of [%s] is left out: the world keeps no objects of that class", entity->ID,
            section.c_str());
        F_entity_Destroy(entity);
    }
    return object;
}

CSE_ALifeDynamicObject* CALifeObjectRegistry::get_object(IReader& file_stream)
{
    ServerEntityLoading loading;
    loading.add(file_stream, file_stream);
    loading.run();
    return take_object(loading, 0);
}

u32 CALifeObjectRegistry::load(IReader& file_stream)
{
    Msg("* Loading objects...");
    R_ASSERT2(file_stream.find_chunk(OBJECT_CHUNK_DATA), "Can't find chunk OBJECT_CHUNK_DATA!");

    m_objects.clear();
    m_objectIndex.fill(nullptr);
    for (auto& typeWords : m_saveExtensionObjectTypes)
        typeWords.fill(0);

    // An object is two packets, and a packet a size at the least.
    const u32 count = file_stream.whole(file_stream.r_u32(), 2 * sizeof(u16));
    XmsGame::ResetSkippedObjects();
    ServerEntityLoading loading;
    for (u32 index = 0; index < count; ++index)
        loading.add(file_stream, file_stream);
    loading.run();
    CTimer timer;
    timer.Start();
    u32 left_out = 0;
    for (u32 index = 0; index < count; ++index)
    {
        CSE_ALifeDynamicObject* object = take_object(loading, index);
        if (object && (object->ID == ALife::_OBJECT_ID(-1) || m_objectIndex[object->ID]))
        {
            Msg("! Saved object [%u] of [%s] is left out: its number is none or another object's", object->ID,
                object->s_name.c_str());
            CSE_Abstract* entity = object;
            F_entity_Destroy(entity);
            object = nullptr;
        }
        if (object)
            add(object);
        else
            ++left_out;
    }

    if (const u32 skipped = XmsGame::SkippedObjectCount())
        Msg("! XMS: %u of %u saved object(s) skipped (their modules are not installed)", skipped, count);
    Msg("* %u objects are successfully loaded: made in %.1f ms, read in %.1f ms, %u of them in turn in %.1f ms",
        count - left_out, loading.made_ms(), loading.read_ms(), loading.read_in_turn(), timer.GetElapsed_sec() * 1000.f);
    return left_out;
}

u32 CALifeObjectRegistry::remove_orphans()
{
    // Parent and child.
    xr_vector<std::pair<ALife::_OBJECT_ID, ALife::_OBJECT_ID>> held;
    xr_vector<ALife::_OBJECT_ID> orphans;
    for (const auto& [id, object] : m_objects)
    {
        const ALife::_OBJECT_ID parent = object->ID_Parent;
        if (parent == ALife::_OBJECT_ID(-1))
            continue;
        if (m_objectIndex[parent])
            held.emplace_back(parent, id);
        else
            orphans.push_back(id);
    }
    if (orphans.empty())
        return 0;

    std::sort(held.begin(), held.end());
    for (size_t i = 0; i < orphans.size(); ++i)
    {
        const ALife::_OBJECT_ID parent = orphans[i];
        for (auto it = std::lower_bound(held.begin(), held.end(), std::pair(parent, ALife::_OBJECT_ID(0)));
             it != held.end() && it->first == parent; ++it)
            orphans.push_back(it->second);
    }
    for (const ALife::_OBJECT_ID id : orphans)
    {
        CSE_Abstract* object = m_objectIndex[id];
        remove(id);
        F_entity_Destroy(object);
    }
    return u32(orphans.size());
}
