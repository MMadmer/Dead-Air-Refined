// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "save_extension_gameplay.h"
#include "save_components.h"
#include "xms_game.h"

#include "Actor.h"
#include "ActorHelmet.h"
#include "Artefact.h"
#include "Weapon.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "xrServer.h"
#include "xrEngine/IGame_Persistent.h"
#include "da_ai_knowledge.h"
#include "da_ai_profile.h"
#include "voxel_terrain_game.h"

#include <bit>
#include <cmath>
#include <limits>
#include <type_traits>

namespace SaveExtensionGameplay
{
namespace
{
constexpr u32 actorAdrenalineChunkType = SaveExtensionChunkIds::ActorAdrenaline;
constexpr u32 artefactOverrideChunkType = SaveExtensionChunkIds::ArtefactOverrides;
constexpr u32 environmentSeasonChunkType = SaveExtensionChunkIds::EnvironmentSeason;
constexpr u16 chunkVersion = 1;
constexpr size_t countSize = sizeof(u32);
constexpr size_t weaponFoulingRecordSize = 6 * sizeof(u16) + sizeof(u32);
constexpr size_t actorRecordSize = 2 * sizeof(u16) + sizeof(u32) + sizeof(float);
constexpr size_t helmetRecordSize = 2 * sizeof(u16) + sizeof(u32);
constexpr size_t artefactRecordSize = 2 * sizeof(u16) + 2 * sizeof(u32) +
    artefactOverrideValueCount * sizeof(float);
constexpr u32 maxObjectRecords = std::numeric_limits<u16>::max();
constexpr u32 artefactKnownMask = (1u << artefactOverrideValueCount) - 1u;

// An id is somebody else's after that many others, whenever the game is saved and loaded in between.
constexpr size_t maxGivenBackIds = 4096;
xr_vector<u16> givenBackIds;

template <typename T>
void write_value(u8*& cursor, const T& value)
{
    static_assert(std::is_unsigned_v<T>);
    for (size_t index = 0; index < sizeof(value); ++index)
        cursor[index] = static_cast<u8>(value >> (index * 8));
    cursor += sizeof(value);
}

void write_value(u8*& cursor, float value)
{
    write_value(cursor, std::bit_cast<u32>(value));
}

template <typename T>
void read_value(const u8*& cursor, T& value)
{
    static_assert(std::is_unsigned_v<T>);
    value = 0;
    for (size_t index = 0; index < sizeof(value); ++index)
        value |= static_cast<T>(cursor[index]) << (index * 8);
    cursor += sizeof(value);
}

void read_value(const u8*& cursor, float& value)
{
    u32 bits = 0;
    read_value(cursor, bits);
    value = std::bit_cast<float>(bits);
}

bool decode_count(const xr_vector<u8>& payload, size_t recordSize, u32& count, const u8*& cursor)
{
    if (payload.size() < countSize)
        return false;

    cursor = payload.data();
    read_value(cursor, count);
    return count <= maxObjectRecords &&
        payload.size() == countSize + static_cast<size_t>(count) * recordSize;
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

    xr_vector<u8> payload(countSize + records.size() * recordSize);
    u8* cursor = payload.data();
    write_value(cursor, static_cast<u32>(records.size()));
    for (size_t index = 0; index < records.size(); ++index)
    {
        const Record& record = records[index];
        if (record.objectId == u16(-1) || (index && record.objectId <= records[index - 1].objectId) || !encoder(record, cursor))
            return false;
    }
    add_mutation(mutations, type, std::move(payload), !records.empty());
    return true;
}

bool encode_fouling_record(const SWeaponFoulingSaveState& record, u8*& cursor)
{
    if (record.reserved || (!record.fouling && !record.stress && !record.wear && !record.foulingStage))
        return false;

    write_value(cursor, record.objectId);
    write_value(cursor, record.reserved);
    write_value(cursor, record.sectionChecksum);
    write_value(cursor, record.fouling);
    write_value(cursor, record.stress);
    write_value(cursor, record.wear);
    write_value(cursor, record.foulingStage);
    return true;
}

bool decode_fouling_chunk(const xr_vector<u8>& payload, xr_vector<SWeaponFoulingSaveState>& records)
{
    u32 count = 0;
    const u8* cursor = nullptr;
    if (!decode_count(payload, weaponFoulingRecordSize, count, cursor))
        return false;

    records.clear();
    records.reserve(count);
    u32 skipped = 0;
    for (u32 i = 0; i < count; ++i)
    {
        SWeaponFoulingSaveState record;
        read_value(cursor, record.objectId);
        read_value(cursor, record.reserved);
        read_value(cursor, record.sectionChecksum);
        read_value(cursor, record.fouling);
        read_value(cursor, record.stress);
        read_value(cursor, record.wear);
        read_value(cursor, record.foulingStage);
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

bool encode_actor_record(const SActorAdrenalineSaveState& record, u8*& cursor)
{
    if (!std::isfinite(record.remaining) || record.remaining <= 0.f)
        return false;

    write_value(cursor, record.objectId);
    write_value(cursor, u16{});
    write_value(cursor, record.sectionChecksum);
    write_value(cursor, record.remaining);
    return true;
}

bool decode_actor_chunk(const xr_vector<u8>& payload, xr_vector<SActorAdrenalineSaveState>& records)
{
    u32 count = 0;
    const u8* cursor = nullptr;
    if (!decode_count(payload, actorRecordSize, count, cursor))
        return false;

    records.clear();
    records.reserve(count);
    u32 skipped = 0;
    for (u32 i = 0; i < count; ++i)
    {
        SActorAdrenalineSaveState record;
        u16 reserved = 0;
        read_value(cursor, record.objectId);
        read_value(cursor, reserved);
        read_value(cursor, record.sectionChecksum);
        read_value(cursor, record.remaining);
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

bool encode_helmet_record(const SHelmetFilterSaveState& record, u8*& cursor)
{
    write_value(cursor, record.objectId);
    write_value(cursor, record.elapsed);
    write_value(cursor, record.sectionChecksum);
    return true;
}

bool decode_helmet_chunk(const xr_vector<u8>& payload, xr_vector<SHelmetFilterSaveState>& records)
{
    u32 count = 0;
    const u8* cursor = nullptr;
    if (!decode_count(payload, helmetRecordSize, count, cursor))
        return false;

    records.clear();
    records.reserve(count);
    u32 skipped = 0;
    for (u32 i = 0; i < count; ++i)
    {
        SHelmetFilterSaveState record;
        read_value(cursor, record.objectId);
        read_value(cursor, record.elapsed);
        read_value(cursor, record.sectionChecksum);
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

bool artefact_record_valid(const SArtefactOverrideSaveState& record)
{
    const u32 knownMask = record.changedMask & artefactKnownMask;
    if (record.objectId == u16(-1) || !knownMask)
        return false;

    for (u32 index = 0; index < artefactOverrideValueCount; ++index)
    {
        if ((knownMask & (1u << index)) && !std::isfinite(record.values[index]))
            return false;
    }
    return true;
}

bool encode_artefact_record(const SArtefactOverrideSaveState& record, u8*& cursor)
{
    if (!artefact_record_valid(record))
        return false;

    write_value(cursor, record.objectId);
    write_value(cursor, u16{});
    write_value(cursor, record.sectionChecksum);
    write_value(cursor, record.changedMask & artefactKnownMask);
    for (const float value : record.values)
        write_value(cursor, value);
    return true;
}

bool decode_artefact_chunk(const xr_vector<u8>& payload, xr_vector<SArtefactOverrideSaveState>& records)
{
    u32 count = 0;
    const u8* cursor = nullptr;
    if (!decode_count(payload, artefactRecordSize, count, cursor))
        return false;

    records.clear();
    records.reserve(count);
    u32 skipped = 0;
    for (u32 i = 0; i < count; ++i)
    {
        SArtefactOverrideSaveState record;
        u16 reserved = 0;
        read_value(cursor, record.objectId);
        read_value(cursor, reserved);
        read_value(cursor, record.sectionChecksum);
        read_value(cursor, record.changedMask);
        for (float& value : record.values)
            read_value(cursor, value);
        record.changedMask &= artefactKnownMask;
        if (reserved || !artefact_record_valid(record))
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
    const u8* cursor = nullptr;
    if (!decode_count(payload, sizeof(u16), count, cursor) || count > maxGivenBackIds)
        return false;
    ids.resize(count);
    for (u16& id : ids)
        read_value(cursor, id);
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
    records.actors = CActor::CollectAdrenalineSaveState();
    records.helmets = CHelmet::CollectFilterSaveState();
    records.artefacts = CArtefact::CollectOverrideSaveState();
    if (!encode(records, mutations))
        return false;

    const float season = g_pGamePersistent ? g_pGamePersistent->Environment().season : 0.f;
    if (!std::isfinite(season))
        return false;
    xr_vector<u8> seasonPayload(sizeof(season));
    u8* cursor = seasonPayload.data();
    write_value(cursor, season);
    add_mutation(mutations, environmentSeasonChunkType, std::move(seasonPayload), season != 0.f);

    if (ai().get_alife())
    {
        const xr_vector<u16> ids = ai().alife().server().Ids().GivenBack(maxGivenBackIds);
        xr_vector<u8> payload(countSize + ids.size() * sizeof(u16));
        cursor = payload.data();
        write_value(cursor, u32(ids.size()));
        for (const u16 id : ids)
            write_value(cursor, id);
        add_mutation(mutations, SaveExtensionChunkIds::GivenBackIds, std::move(payload), !ids.empty());
    }

    // XMS: the modules of the save and their own data, then their objects and what the game's objects carry of them
    XmsGame::CollectSaveMutations(mutations);
    if (!XmsSaves::CollectMutations(mutations))
        return false;

    xr_vector<u8> knowledge, traits;
    if (!DaAi::Know::save(knowledge) || !DaAi::Traits::save(traits))
        return false;
    const bool knowledgePresent = !knowledge.empty(), traitsPresent = !traits.empty();
    add_mutation(mutations, SaveExtensionChunkIds::AiKnowledge, std::move(knowledge), knowledgePresent);
    add_mutation(mutations, SaveExtensionChunkIds::AiTraits, std::move(traits), traitsPresent);

    VoxelGame::CaptureSaved(mutations);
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
            CActor::StageAdrenalineSaveState(records);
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
        float season = 0.f;
        if (chunk->payload.size() == sizeof(season))
        {
            const u8* cursor = chunk->payload.data();
            read_value(cursor, season);
        }
        if (chunk->payload.size() == sizeof(season) && std::isfinite(season) && g_pGamePersistent)
            g_pGamePersistent->Environment().SetSeason(season);
        else
            report_invalid_chunk("SEA1");
    }

    if (const auto* chunk = supported_chunk(chunks, SaveExtensionChunkIds::GivenBackIds))
    {
        if (!decode_ids(chunk->payload, givenBackIds))
            report_invalid_chunk("IDS1");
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

    VoxelGame::StageSaved(chunks);
    SaveComponents::stage(chunks);
}

void clear_state()
{
    CActor::ClearAdrenalineSaveState();
    CHelmet::ClearFilterSaveState();
    CArtefact::ClearOverrideSaveState();
    CWeapon::ClearExtendedSaveState();
    if (g_pGamePersistent)
        g_pGamePersistent->Environment().SetSeason(0.f);
    givenBackIds.clear();
    // [ai:know] begin clear_state
    DaAi::Know::clear_staged();
    // [ai:know] end clear_state
    DaAi::Traits::clear();
    VoxelGame::ClearSaved();
    SaveComponents::clear();
}

void forget_object(const CSE_Abstract& serverObject)
{
    CActor::ForgetAdrenalineSaveState(serverObject);
    CHelmet::ForgetFilterSaveState(serverObject);
    CArtefact::ForgetOverrideSaveState(serverObject);
    CWeapon::ForgetExtendedSaveState(serverObject);
    // [ai:know] begin forget_object
    DaAi::Know::forget_saved(serverObject.ID);
    // [ai:know] end forget_object
    DaAi::Traits::forget(serverObject.ID);
    XmsSaves::ForgetObject(serverObject.ID);
    SaveComponents::forget(serverObject.ID);
}

std::span<const u16> given_back_ids() { return givenBackIds; }
}
