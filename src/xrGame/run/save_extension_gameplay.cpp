// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/save_extension_gameplay.h"
#include "base/save_bytes.h"
#include "alife/save_components.h"
#include "alife/xms_game.h"

#include "item/ActorHelmet.h"
#include "item/Artefact.h"
#include "item/Weapon.h"
#include "base/ai_space.h"
#include "alife/alife_simulator.h"
#include "alife/xrServer.h"
#include "xrEngine/IGame_Persistent.h"
#include "creature/da_ai_knowledge.h"
#include "creature/da_ai_profile.h"
#include "creature/da_ai_social.h"
#include "player/Adrenaline.h"
#include "level/ground_water_game.h"
#include "level/voxel_terrain_game.h"
#include "run/life_game.h"

#include <cmath>
#include <limits>
#include "alife/alife_simulator_base.h"
#include "base/artefact_overrides.h"
#include "base/factions.h"
#include "base/object_ids.h"
#include "base/save_extension_chunk_ids.h"
#include "xrEngine/Environment.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/alife_object_registry.h"

namespace SaveExtensionGameplay
{
namespace
{
constexpr u32 actorAdrenalineChunkType = SaveExtensionChunkIds::ActorAdrenaline;
constexpr u32 artefactOverrideChunkType = SaveExtensionChunkIds::ArtefactOverrides;
constexpr u32 environmentSeasonChunkType = SaveExtensionChunkIds::EnvironmentSeason;
constexpr u32 lifeChunkTypes[]{
    SaveExtensionChunkIds::LifeZone, SaveExtensionChunkIds::LifeWorld, SaveExtensionChunkIds::LifeJournal};
constexpr u16 chunkVersion = 1;
constexpr size_t countSize = sizeof(u32);
constexpr size_t weaponFoulingRecordSize = 6 * sizeof(u16) + sizeof(u32);
constexpr size_t actorRecordSize = 2 * sizeof(u16) + sizeof(u32) + sizeof(float);
constexpr size_t helmetRecordSize = 2 * sizeof(u16) + sizeof(u32);
constexpr size_t artefactRecordSize = 2 * sizeof(u16) + 2 * sizeof(u32) +
    artefactOverrideValueCount * sizeof(float);
constexpr u32 maxObjectRecords = std::numeric_limits<u16>::max();

// An id is somebody else's after that many others, whenever the game is saved and loaded in between.
constexpr size_t maxGivenBackIds = 4096;
xr_vector<u16> givenBackIds;

// Whether the payload is a count and that many records of this size, which are what is left to read then.
bool read_count(SaveBytes::Reader& payload, size_t recordSize, u32& count)
{
    payload.read(count);
    return payload.good() && count <= maxObjectRecords && payload.left() == static_cast<size_t>(count) * recordSize;
}

template <typename T>
u32 discard_duplicate_ids(xr_vector<T>& records)
{
    std::sort(records.begin(), records.end(), [](const T& left, const T& right)
    {
        return left.objectId < right.objectId;
    });

    size_t output = 0;
    u32 discarded = 0;
    for (size_t index = 0; index < records.size();)
    {
        size_t next = index + 1;
        while (next < records.size() && records[next].objectId == records[index].objectId)
            ++next;
        if (next == index + 1)
            records[output++] = std::move(records[index]);
        else
            discarded += static_cast<u32>(next - index);
        index = next;
    }
    records.resize(output);
    return discarded;
}

void report_skipped_records(pcstr name, u32 count)
{
    if (count)
        Msg("! Ignored %u semantically invalid records in save-extension chunk '%s'", count, name);
}

void add_mutation(ChunkMutationList& mutations, u32 type, xr_vector<u8> payload, bool present)
{
    mutations.push_back({{type, chunkVersion, 0, std::move(payload)}, chunkVersion, !present});
}

// The chunk of the records of objects, by the objects' ids. False when a record is none that a load would take.
template <typename Record, typename Encoder>
bool add_records(ChunkMutationList& mutations, u32 type, const xr_vector<Record>& records, size_t recordSize, Encoder&& encoder)
{
    if (records.size() > maxObjectRecords)
        return false;

    xr_vector<u8> payload;
    payload.reserve(countSize + records.size() * recordSize);
    SaveBytes::Writer writer(payload);
    writer.write(static_cast<u32>(records.size()));
    for (size_t index = 0; index < records.size(); ++index)
    {
        const Record& record = records[index];
        if (record.objectId == u16(-1) || (index && record.objectId <= records[index - 1].objectId) || !encoder(record, writer))
            return false;
    }
    add_mutation(mutations, type, std::move(payload), !records.empty());
    return true;
}

bool encode_fouling_record(const SWeaponFoulingSaveState& record, SaveBytes::Writer& writer)
{
    if (record.reserved || (!record.fouling && !record.stress && !record.wear && !record.foulingStage))
        return false;

    writer.write(record.objectId);
    writer.write(record.reserved);
    writer.write(record.sectionChecksum);
    writer.write(record.fouling);
    writer.write(record.stress);
    writer.write(record.wear);
    writer.write(record.foulingStage);
    return true;
}

bool decode_fouling_chunk(const xr_vector<u8>& payload, xr_vector<SWeaponFoulingSaveState>& records)
{
    u32 count = 0;
    SaveBytes::Reader reader(payload);
    if (!read_count(reader, weaponFoulingRecordSize, count))
        return false;

    records.clear();
    records.reserve(count);
    u32 skipped = 0;
    for (u32 i = 0; i < count; ++i)
    {
        SWeaponFoulingSaveState record;
        reader.read(record.objectId, record.reserved, record.sectionChecksum, record.fouling, record.stress, record.wear,
            record.foulingStage);
        if (record.objectId == u16(-1) || record.reserved ||
            (!record.fouling && !record.stress && !record.wear && !record.foulingStage))
        {
            ++skipped;
            continue;
        }
        records.push_back(record);
    }
    skipped += discard_duplicate_ids(records);
    report_skipped_records("WFL1", skipped);
    return true;
}

bool encode_actor_record(const SActorAdrenalineSaveState& record, SaveBytes::Writer& writer)
{
    if (!std::isfinite(record.remaining) || record.remaining <= 0.f)
        return false;

    writer.write(record.objectId);
    writer.write(u16{});
    writer.write(record.sectionChecksum);
    writer.write(record.remaining);
    return true;
}

bool decode_actor_chunk(const xr_vector<u8>& payload, xr_vector<SActorAdrenalineSaveState>& records)
{
    u32 count = 0;
    SaveBytes::Reader reader(payload);
    if (!read_count(reader, actorRecordSize, count))
        return false;

    records.clear();
    records.reserve(count);
    u32 skipped = 0;
    for (u32 i = 0; i < count; ++i)
    {
        SActorAdrenalineSaveState record;
        u16 reserved = 0;
        reader.read(record.objectId, reserved, record.sectionChecksum, record.remaining);
        if (record.objectId == u16(-1) || reserved || !std::isfinite(record.remaining) || record.remaining <= 0.f)
        {
            ++skipped;
            continue;
        }
        records.push_back(record);
    }
    skipped += discard_duplicate_ids(records);
    report_skipped_records("ADR1", skipped);
    return true;
}

bool encode_helmet_record(const SHelmetFilterSaveState& record, SaveBytes::Writer& writer)
{
    writer.write(record.objectId);
    writer.write(record.elapsed);
    writer.write(record.sectionChecksum);
    return true;
}

bool decode_helmet_chunk(const xr_vector<u8>& payload, xr_vector<SHelmetFilterSaveState>& records)
{
    u32 count = 0;
    SaveBytes::Reader reader(payload);
    if (!read_count(reader, helmetRecordSize, count))
        return false;

    records.clear();
    records.reserve(count);
    u32 skipped = 0;
    for (u32 i = 0; i < count; ++i)
    {
        SHelmetFilterSaveState record;
        reader.read(record.objectId, record.elapsed, record.sectionChecksum);
        if (record.objectId == u16(-1))
        {
            ++skipped;
            continue;
        }
        records.push_back(record);
    }
    skipped += discard_duplicate_ids(records);
    report_skipped_records("HFT1", skipped);
    return true;
}

bool encode_artefact_record(const SArtefactOverrideSaveState& record, SaveBytes::Writer& writer)
{
    if (!record.valid())
        return false;

    writer.write(record.objectId);
    writer.write(u16{});
    writer.write(record.sectionChecksum);
    writer.write(record.changedMask & SArtefactOverrideSaveState::known_mask);
    for (const float value : record.values)
        writer.write(value);
    return true;
}

bool decode_artefact_chunk(const xr_vector<u8>& payload, xr_vector<SArtefactOverrideSaveState>& records)
{
    u32 count = 0;
    SaveBytes::Reader reader(payload);
    if (!read_count(reader, artefactRecordSize, count))
        return false;

    records.clear();
    records.reserve(count);
    u32 skipped = 0;
    for (u32 i = 0; i < count; ++i)
    {
        SArtefactOverrideSaveState record;
        u16 reserved = 0;
        reader.read(record.objectId, reserved, record.sectionChecksum, record.changedMask);
        for (float& value : record.values)
            reader.read(value);
        record.changedMask &= SArtefactOverrideSaveState::known_mask;
        if (reserved || !record.valid())
        {
            ++skipped;
            continue;
        }
        records.push_back(record);
    }
    skipped += discard_duplicate_ids(records);
    report_skipped_records("AFO1", skipped);
    return true;
}

const SaveExtensionContainer::Chunk* supported_chunk(
    const SaveExtensionContainer::ChunkList& chunks, u32 type)
{
    const SaveExtensionContainer::Chunk* chunk = SaveExtensionContainer::find_chunk(chunks, type);
    return chunk && chunk->version == chunkVersion && !chunk->flags ? chunk : nullptr;
}

bool decode_ids(const xr_vector<u8>& payload, xr_vector<u16>& ids)
{
    u32 count = 0;
    SaveBytes::Reader reader(payload);
    if (!read_count(reader, sizeof(u16), count) || count > maxGivenBackIds)
        return false;
    ids.resize(count);
    for (u16& id : ids)
        reader.read(id);
    return true;
}

void report_invalid_chunk(pcstr name)
{
    Msg("! Ignored semantically invalid save-extension chunk '%s'", name);
}
}

bool encode(const ObjectRecords& records, ChunkMutationList& mutations)
{
    xr_vector<u8> weapons;
    if (!CWeapon::EncodeExtendedSaveState(records.weapons, weapons))
        return false;
    add_mutation(mutations, weaponExtendedSaveChunkType, std::move(weapons), !records.weapons.empty());
    return add_records(mutations, weaponFoulingSaveChunkType, records.fouling, weaponFoulingRecordSize, encode_fouling_record) &&
        add_records(mutations, actorAdrenalineChunkType, records.actors, actorRecordSize, encode_actor_record) &&
        add_records(mutations, SaveExtensionContainer::legacyHelmetFilterChunkType, records.helmets, helmetRecordSize,
            encode_helmet_record) &&
        add_records(mutations, artefactOverrideChunkType, records.artefacts, artefactRecordSize, encode_artefact_record);
}

bool capture(const CALifeObjectRegistry& world, ChunkMutationList& mutations)
{
    ObjectRecords records;
    CWeapon::CollectExtendedSaveState(records.weapons, records.fouling);
    records.actors = Adrenaline::records();
    records.helmets = CHelmet::CollectFilterSaveState();
    records.artefacts = CArtefact::CollectOverrideSaveState();
    if (!encode(records, mutations))
        return false;

    const float season = g_pGamePersistent ? env::services().season : 0.f;
    if (!std::isfinite(season))
        return false;
    xr_vector<u8> seasonPayload;
    SaveBytes::Writer(seasonPayload).write(season);
    add_mutation(mutations, environmentSeasonChunkType, std::move(seasonPayload), season != 0.f);

    if (ai().get_alife())
    {
        const xr_vector<u16> ids = ai().alife().server().Ids().GivenBack(maxGivenBackIds);
        xr_vector<u8> payload;
        payload.reserve(countSize + ids.size() * sizeof(u16));
        SaveBytes::Writer writer(payload);
        writer.write(u32(ids.size()));
        for (const u16 id : ids)
            writer.write(id);
        add_mutation(mutations, SaveExtensionChunkIds::GivenBackIds, std::move(payload), !ids.empty());
    }

    xr_vector<u8> communities;
    SavedCommunities::Write(communities);
    const bool communitiesPresent = !communities.empty();
    add_mutation(mutations, SaveExtensionChunkIds::CommunityNames, std::move(communities), communitiesPresent);

    // XMS: the modules of the save and their own data, then their objects and what the game's objects carry of them
    XmsGame::CollectSaveMutations(mutations);
    if (!XmsSaves::CollectMutations(mutations))
        return false;

    xr_vector<u8> knowledge, traits, manners;
    if (!DaAi::Know::save(knowledge) || !DaAi::Traits::save(traits))
        return false;
    DaAi::Social::save(manners);
    const bool knowledgePresent = !knowledge.empty(), traitsPresent = !traits.empty(), mannersPresent = !manners.empty();
    add_mutation(mutations, SaveExtensionChunkIds::AiKnowledge, std::move(knowledge), knowledgePresent);
    add_mutation(mutations, SaveExtensionChunkIds::AiTraits, std::move(traits), traitsPresent);
    add_mutation(mutations, SaveExtensionChunkIds::AiSocial, std::move(manners), mannersPresent);

    VoxelGame::CaptureSaved(mutations);
    GroundGame::CaptureSaved(mutations);
    // The state is one nobody changes: it becomes bytes where the save is written. A life that is not up yet leaves the
    // chunks it was loaded from as they are.
    if (const std::shared_ptr<const LifeGame::Saved> saved = LifeGame::Save())
        for (const u32 id : lifeChunkTypes)
            mutations.push_back({ { id, chunkVersion, 0, {} }, chunkVersion, false,
                [saved, id](xr_vector<u8>& payload) { return LifeGame::Write(*saved, id, payload); } });
    SaveComponents::capture(world, mutations);
    return true;
}

bool apply_mutations(SaveExtensionContainer::ChunkList& chunks, ChunkMutationList mutations)
{
    for (size_t index = 0; index < mutations.size(); ++index)
    {
        const auto duplicate = std::find_if(mutations.begin(), mutations.begin() + index,
            [&mutation = mutations[index]](const ChunkMutation& candidate)
            {
                return candidate.chunk.type == mutation.chunk.type;
            });
        if (duplicate != mutations.begin() + index)
            return false;
    }

    for (ChunkMutation& mutation : mutations)
    {
        if (mutation.write && !mutation.write(mutation.chunk.payload))
            continue;
        const SaveExtensionContainer::UpdateResult result = mutation.erase ?
            SaveExtensionContainer::erase_supported_chunk(
                chunks, mutation.chunk.type, mutation.newestSupportedVersion) :
            SaveExtensionContainer::upsert_supported_chunk(
                chunks, std::move(mutation.chunk), mutation.newestSupportedVersion);
        if (result != SaveExtensionContainer::UpdateResult::Updated &&
            result != SaveExtensionContainer::UpdateResult::PreservedNewer)
        {
            return false;
        }
    }
    return true;
}

void stage_chunks(const SaveExtensionContainer::ChunkList& chunks)
{
    clear_state();

    if (const auto* chunk = supported_chunk(chunks, actorAdrenalineChunkType))
    {
        xr_vector<SActorAdrenalineSaveState> records;
        if (decode_actor_chunk(chunk->payload, records))
            Adrenaline::stage(records);
        else
            report_invalid_chunk("ADR1");
    }

    if (const auto* chunk = supported_chunk(chunks, SaveExtensionContainer::legacyHelmetFilterChunkType))
    {
        xr_vector<SHelmetFilterSaveState> records;
        if (decode_helmet_chunk(chunk->payload, records))
            CHelmet::StageFilterSaveState(records);
        else
            report_invalid_chunk("HFT1");
    }

    if (const auto* chunk = supported_chunk(chunks, artefactOverrideChunkType))
    {
        xr_vector<SArtefactOverrideSaveState> records;
        if (decode_artefact_chunk(chunk->payload, records))
            CArtefact::StageOverrideSaveState(records);
        else
            report_invalid_chunk("AFO1");
    }

    if (const auto* chunk = supported_chunk(chunks, weaponExtendedSaveChunkType))
    {
        xr_vector<SWeaponExtendedSaveState> records;
        if (!CWeapon::DecodeExtendedSaveState(chunk->payload, records) ||
            !CWeapon::StageExtendedSaveState(records))
        {
            report_invalid_chunk("WEX1");
        }
    }

    if (const auto* chunk = supported_chunk(chunks, weaponFoulingSaveChunkType))
    {
        xr_vector<SWeaponFoulingSaveState> records;
        if (!decode_fouling_chunk(chunk->payload, records) || !CWeapon::StageFoulingSaveState(records))
            report_invalid_chunk("WFL1");
    }

    if (const auto* chunk = supported_chunk(chunks, environmentSeasonChunkType))
    {
        SaveBytes::Reader reader(chunk->payload);
        const float season = reader.read<float>();
        if (reader.good() && reader.finished() && std::isfinite(season) && g_pGamePersistent)
            env::services().SetSeason(season);
        else
            report_invalid_chunk("SEA1");
    }

    if (const auto* chunk = supported_chunk(chunks, SaveExtensionChunkIds::GivenBackIds))
    {
        if (!decode_ids(chunk->payload, givenBackIds))
            report_invalid_chunk("IDS1");
    }

    if (const auto* chunk = supported_chunk(chunks, SaveExtensionChunkIds::CommunityNames))
    {
        if (!SavedCommunities::Stage(chunk->payload))
            report_invalid_chunk("REL1");
    }

    // [ai:know] begin stage
    if (const auto* chunk = supported_chunk(chunks, SaveExtensionChunkIds::AiKnowledge))
    {
        if (!DaAi::Know::stage(chunk->payload))
            report_invalid_chunk("AIK1");
    }
    // [ai:know] end stage

    if (const auto* chunk = supported_chunk(chunks, SaveExtensionChunkIds::AiTraits))
    {
        if (!DaAi::Traits::stage(chunk->payload))
            report_invalid_chunk("AIT1");
    }

    if (const auto* chunk = supported_chunk(chunks, SaveExtensionChunkIds::AiSocial))
    {
        if (!DaAi::Social::stage(chunk->payload))
            report_invalid_chunk("AIS1");
    }

    VoxelGame::StageSaved(chunks);
    GroundGame::StageSaved(chunks);
    SaveComponents::stage(chunks);

    const auto life_payload = [&chunks](const u32 id) -> std::span<const u8> {
        const auto* const chunk = supported_chunk(chunks, id);
        return chunk ? std::span<const u8>(chunk->payload) : std::span<const u8>();
    };
    LifeGame::Loaded({ life_payload(SaveExtensionChunkIds::LifeZone), life_payload(SaveExtensionChunkIds::LifeWorld),
        life_payload(SaveExtensionChunkIds::LifeJournal) });
}

void clear_state()
{
    LifeGame::End();
    Adrenaline::forget_staged();
    CHelmet::ClearFilterSaveState();
    CArtefact::ClearOverrideSaveState();
    CWeapon::ClearExtendedSaveState();
    if (g_pGamePersistent)
        env::services().SetSeason(0.f);
    givenBackIds.clear();
    SavedCommunities::Clear();
    // [ai:know] begin clear_state
    DaAi::Know::clear_staged();
    // [ai:know] end clear_state
    DaAi::Traits::clear();
    DaAi::Social::clear();
    VoxelGame::ClearSaved();
    GroundGame::ClearSaved();
    SaveComponents::clear();
}

void forget_object(const CSE_Abstract& serverObject)
{
    Adrenaline::forget_staged(serverObject);
    CHelmet::ForgetFilterSaveState(serverObject);
    CArtefact::ForgetOverrideSaveState(serverObject);
    CWeapon::ForgetExtendedSaveState(serverObject);
    // [ai:know] begin forget_object
    DaAi::Know::forget_saved(serverObject.ID);
    // [ai:know] end forget_object
    DaAi::Traits::forget(serverObject.ID);
    DaAi::Social::forget(serverObject.ID);
    XmsSaves::ForgetObject(serverObject.ID);
    SaveComponents::forget(serverObject.ID);
}

std::span<const u16> given_back_ids() { return givenBackIds; }
}
