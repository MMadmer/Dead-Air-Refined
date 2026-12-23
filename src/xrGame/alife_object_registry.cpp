////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_object_registry.cpp
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife object registry
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife_object_registry.h"
#include "alife_object_snapshot.h"
#include "xms_game.h"
#include "xrCore/XMS/xms_core.h"
#include "ai_debug.h"
#include "xrServerEntities/xrMessages.h"
#include "xrServer_Objects_ALife_Items.h"
#include "xrServer_Objects_ALife_Monsters.h"

#include <bit>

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

CSE_ALifeDynamicObject* CALifeObjectRegistry::get_object(IReader& file_stream)
{
    NET_Packet packet;
    return get_object(file_stream, packet);
}

namespace
{
// Zeros past a record's end, so a reader that runs past it reads zeros there instead of ending the game; the record's
// own size tells whether it did (the spawn file's records are read so too, server_entity_wrapper.cpp).
constexpr u32 SavedRecordPadding = 256;

u32 pad_saved_record(NET_Packet& packet)
{
    const u32 size = packet.B.count;
    const u32 padding = std::min(SavedRecordPadding, NET_PacketSizeLimit - size);
    std::fill_n(packet.B.data + size, padding, u8{});
    packet.B.count = size + padding;
    return size;
}

// Why an object's record reads past its end, for its line: a module changed its section's class, so the save (made
// without the module) wrote it by the class the game gives the section.
void why_unread(pcstr section, xr_string& why)
{
    const shared_str before = XMS::ClassBeforeModules(shared_str(section));
    if (!before)
    {
        why = "the class its section has now is not the one it was saved by";
        return;
    }
    const XMS::Module* m = XMS::ModuleOfSection(shared_str(section));
    why = make_string("it was saved as %s, the class the game gives [%s]; module [%s] makes it %s", before.c_str(), section,
        m ? m->id.c_str() : "?", pSettings->r_string(section, "class"));
}
} // namespace

CSE_ALifeDynamicObject* CALifeObjectRegistry::get_object(IReader& file_stream, NET_Packet& packet)
{
    u16 u_id;
    // Spawn
    packet.B.count = file_stream.r_u16();
    CHECK_OR_EXIT(packet.B.count < NET_PacketSizeLimit,
        make_string("Invalid spawn packet size: %u", packet.B.count));
    file_stream.r(packet.B.data, packet.B.count);
    // (Kept for a second reading below: the update comes into the same packet.)
    static thread_local xr_vector<u8> spawn_bytes;
    spawn_bytes.assign(packet.B.data, packet.B.data + packet.B.count);
    const u32 spawn_size = pad_saved_record(packet);
    packet.r_begin(u_id);
    R_ASSERT2(M_SPAWN == u_id, "Invalid packet ID (!= M_SPAWN)");

    shared_str s_name;
    packet.r_stringZ(s_name);
#ifdef DEBUG
    if (psAI_Flags.test(aiALife))
    {
        Msg("Loading object %s [%d]b", s_name.c_str(), packet.B.count);
    }
#endif
    // XMS: an object whose section vanished (its module was removed) is
    // skipped instead of killing the load; the u16 length prefixes keep the
    // stream framing intact
    const bool known_section = pSettings->section_exist(s_name) && pSettings->line_exist(s_name, "class");
    CSE_Abstract* tpSE_Abstract = known_section ? F_entity_Create(s_name.c_str(), true) : nullptr;
    if (!tpSE_Abstract)
    {
        XmsGame::NoteSkippedObject(s_name.c_str());
        const u32 update_size = file_stream.r_u16();
        CHECK_OR_EXIT(update_size < NET_PacketSizeLimit,
            make_string("Invalid update packet size: %u", update_size));
        file_stream.advance(update_size);
        return nullptr;
    }
    CSE_ALifeDynamicObject* tpALifeDynamicObject = smart_cast<CSE_ALifeDynamicObject*>(tpSE_Abstract);
    R_ASSERT2(tpALifeDynamicObject, "Non-ALife object in the saved game!");
    tpALifeDynamicObject->Spawn_Read(packet);
    const bool spawn_unread = packet.r_tell() > spawn_size;

    // Update
    const u32 update_size = file_stream.r_u16();
    CHECK_OR_EXIT(update_size < NET_PacketSizeLimit, make_string("Invalid update packet size: %u", update_size));
    packet.B.count = update_size;
    file_stream.r(packet.B.data, update_size);
    pad_saved_record(packet);

    // A record its class reads past the end of was written by another class: the save was made while the section had
    // another class (a module that changes the class of a section of the game, enabled after the save; a mod's config).
    // Its spawn data is the object as the game describes it - place, owner, condition, a weapon's ammo, addons and
    // state, the STATE every class of a kind shares -, so the object is made from that alone, its live state (a
    // physics pose, a weapon's zoom and fire mode, a shotgun's cartridge list) at its class's defaults. (Unpadded, the
    // reader ran past the record and ended the game: "NET_Packet read overflow".)
    packet.r_begin(u_id);
    R_ASSERT2(M_UPDATE == u_id, "Invalid packet ID (!= M_UPDATE)");
    tpALifeDynamicObject->UPDATE_Read(packet);
    if (!spawn_unread && packet.r_tell() <= update_size)
        return tpALifeDynamicObject;

    xr_string why;
    why_unread(s_name.c_str(), why);
    const u16 id = tpALifeDynamicObject->ID;
    F_entity_Destroy(tpSE_Abstract);
    if (spawn_unread)
    {
        // Not even its spawn data is the class's: nothing of it can be told, it stays out of the world.
        Msg("! Saved object [%u] of [%s] is left out: its spawn data is not its class's (%s)", id, s_name.c_str(),
            why.c_str());
        return nullptr;
    }
    Msg("! Saved object [%u] of [%s]: its saved state is not its class's (%s); it is made from its spawn data", id,
        s_name.c_str(), why.c_str());
    tpSE_Abstract = F_entity_Create(s_name.c_str(), true);
    tpALifeDynamicObject = smart_cast<CSE_ALifeDynamicObject*>(tpSE_Abstract);
    R_ASSERT2(tpALifeDynamicObject, "Non-ALife object in the saved game!");
    std::copy(spawn_bytes.begin(), spawn_bytes.end(), packet.B.data);
    packet.B.count = u32(spawn_bytes.size());
    pad_saved_record(packet);
    packet.r_begin(u_id);
    tpALifeDynamicObject->Spawn_Read(packet);
    return tpALifeDynamicObject;
}

u32 CALifeObjectRegistry::load(IReader& file_stream)
{
    Msg("* Loading objects...");
    R_ASSERT2(file_stream.find_chunk(OBJECT_CHUNK_DATA), "Can't find chunk OBJECT_CHUNK_DATA!");

    m_objects.clear();
    m_objectIndex.fill(nullptr);
    for (auto& typeWords : m_saveExtensionObjectTypes)
        typeWords.fill(0);

    const u32 count = file_stream.r_u32();
    u32 left_out = 0;
    // Reuse one packet to avoid clearing 16 KiB for every loaded object.
    NET_Packet loadPacket;
    XmsGame::ResetSkippedObjects();
    for (u32 index = 0; index < count; ++index)
    {
        CSE_ALifeDynamicObject* object = get_object(file_stream, loadPacket);
        if (object)
            add(object);
        else
            ++left_out;
    }

    if (const u32 skipped = XmsGame::SkippedObjectCount())
        Msg("! XMS: %u of %u saved object(s) skipped (their modules are not installed)", skipped, count);
    Msg("* %u objects are successfully loaded", count - left_out);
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
