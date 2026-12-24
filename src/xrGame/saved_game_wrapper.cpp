////////////////////////////////////////////////////////////////////////////
//	Module 		: saved_game_wrapper.cpp
//	Created 	: 21.02.2006
//  Modified 	: 21.02.2006
//	Author		: Dmitriy Iassenev
//	Description : saved game wrapper class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "saved_game_wrapper.h"
#include "alife_time_manager.h"
#include "alife_object_registry.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "ai_space.h"
#include "xrAICore/Navigation/game_graph.h"
#include "alife_simulator_header.h"
#include "alife_simulator.h"
#include "alife_spawn_registry.h"
#include "alife_storage_manager.h"
#include "save_extension_container.h"
#include "save_files.h"
#include "saved_world.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

extern LPCSTR alife_section;

namespace
{
struct SaveFileIdentity
{
    xr_string path;
    SaveExtensionContainer::FileSignature signature;
    u64 storageId{};
    std::array<u8, 16> fileId{};
    u64 fileSize{};
    u64 creationTime{};
    u64 lastWriteTime{};
    u64 changeTime{};
    bool strong{};
};

struct SaveSnapshot
{
    SaveFileIdentity identity;
    const u8* data{};

    HANDLE file{INVALID_HANDLE_VALUE};
    HANDLE mapping{};

    SaveSnapshot() = default;
    SaveSnapshot(const SaveSnapshot&) = delete;
    SaveSnapshot& operator=(const SaveSnapshot&) = delete;

    ~SaveSnapshot()
    {
        if (data)
            UnmapViewOfFile(data);
        if (mapping)
            CloseHandle(mapping);
        if (file != INVALID_HANDLE_VALUE)
            CloseHandle(file);
    }

    bool map()
    {
        if (data)
            return true;
        if (!identity.fileSize)
            return false;

        mapping = CreateFileMappingA(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!mapping)
            return false;
        data = static_cast<const u8*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
        return data;
    }
};

using SaveSnapshotPtr = std::shared_ptr<SaveSnapshot>;

struct PreparedSaveData
{
    enum class Status
    {
        Unavailable,
        Invalid,
        Stale,
        Ready
    };

    xr_string name;
    SaveFileIdentity identity;
    std::unique_ptr<u8[]> source;
    SaveSnapshotPtr snapshot;
    CSavedGameWrapper::SaveMetadata metadata;
    Status status{};
};

using PreparedSavePtr = std::shared_ptr<PreparedSaveData>;

std::mutex preparedSaveMutex;
std::condition_variable preparedSaveCondition;
std::shared_future<PreparedSavePtr> preparedSaveFuture;
SaveFileIdentity preparedSaveIdentity;
bool preparedSaveIdentityValid{};
bool preparedSaveReplacing{};

struct PreparedLeaseState
{
    PreparedSavePtr prepared;
    SaveSnapshotPtr pathGuard;
    std::array<SaveSnapshotPtr, 3> companionGuards;
};

void refresh_save_list()
{
    FS.get_path("$game_saves$")->m_Flags.set(FS_Path::flNeedRescan, true);
    FS.rescan_pathes();
}

// The file of a save's world: of this game, else of the older one.
bool find_world(pcstr saved_game_name, string_path& file_name)
{
    for (const pcstr extension : {SAVE_EXTENSION, SAVE_EXTENSION_LEGACY})
        if (Platform::file_info(CSavedGameWrapper::saved_game_full_name(saved_game_name, file_name, extension)))
            return true;
    return false;
}

bool same_identity_metadata(const SaveFileIdentity& left, const SaveFileIdentity& right)
{
    return left.path == right.path && left.storageId == right.storageId && left.fileId == right.fileId &&
        left.fileSize == right.fileSize && left.creationTime == right.creationTime &&
        left.lastWriteTime == right.lastWriteTime && left.changeTime == right.changeTime &&
        left.strong == right.strong;
}

bool same_identity(const SaveFileIdentity& left, const SaveFileIdentity& right)
{
    if (!same_identity_metadata(left, right))
        return false;
    return left.strong ||
        (left.signature.present && right.signature.present && left.signature == right.signature);
}

bool query_save_identity(
    HANDLE file,
    pcstr fileName, SaveFileIdentity& identity)
{
    identity = {};
    identity.path = std::filesystem::path(fileName).lexically_normal().string();
    FILE_BASIC_INFO basic{};
    FILE_STANDARD_INFO standard{};
    if (!GetFileInformationByHandleEx(file, FileBasicInfo, &basic, sizeof(basic)) ||
        !GetFileInformationByHandleEx(file, FileStandardInfo, &standard, sizeof(standard)) ||
        standard.Directory || standard.DeletePending || standard.EndOfFile.QuadPart < 0 ||
        static_cast<u64>(standard.EndOfFile.QuadPart) > std::numeric_limits<u32>::max())
    {
        return false;
    }

    struct StrongFileIdInfo
    {
        u64 volumeSerialNumber;
        std::array<u8, 16> fileId;
    };

    // FileIdInfo is hidden by older target macros but retains this ABI on supported Windows versions.
    constexpr FILE_INFO_BY_HANDLE_CLASS fileIdInfoClass = static_cast<FILE_INFO_BY_HANDLE_CLASS>(18);
    StrongFileIdInfo fileId{};
    const bool fileIdAvailable =
        GetFileInformationByHandleEx(file, fileIdInfoClass, &fileId, sizeof(fileId)) != FALSE;
    identity.strong = fileIdAvailable &&
        std::ranges::any_of(fileId.fileId, [](const u8 value) { return value != 0; });
    if (identity.strong)
    {
        identity.storageId = fileId.volumeSerialNumber;
        identity.fileId = fileId.fileId;
    }
    else
    {
        BY_HANDLE_FILE_INFORMATION fallback{};
        if (!GetFileInformationByHandle(file, &fallback))
            return false;
        identity.storageId = fallback.dwVolumeSerialNumber;
        const u64 fallbackId =
            (static_cast<u64>(fallback.nFileIndexHigh) << 32) | fallback.nFileIndexLow;
        std::memcpy(identity.fileId.data(), &fallbackId, sizeof(fallbackId));
    }

    identity.fileSize = static_cast<u64>(standard.EndOfFile.QuadPart);
    identity.creationTime = static_cast<u64>(basic.CreationTime.QuadPart);
    identity.lastWriteTime = static_cast<u64>(basic.LastWriteTime.QuadPart);
    identity.changeTime = static_cast<u64>(basic.ChangeTime.QuadPart);
    return true;
}

SaveSnapshotPtr open_save_snapshot(pcstr fileName, bool blockReplacement, bool* missing = nullptr)
{
    if (missing)
        *missing = false;
    auto result = std::make_shared<SaveSnapshot>();
    const DWORD sharing = FILE_SHARE_READ | (blockReplacement ? 0 : FILE_SHARE_DELETE);
    result->file = CreateFileA(fileName, GENERIC_READ, sharing, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (result->file == INVALID_HANDLE_VALUE)
    {
        if (missing)
        {
            const DWORD error = GetLastError();
            *missing = error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
        }
        return {};
    }
    if (!query_save_identity(result->file, fileName, result->identity))
        return {};
    return result;
}

bool ensure_signature(SaveSnapshot& snapshot)
{
    if (snapshot.identity.signature.present)
        return true;
    if (!snapshot.map())
        return false;
    snapshot.identity.signature = SaveExtensionContainer::make_signature(
        {snapshot.data, static_cast<size_t>(snapshot.identity.fileSize)});
    return true;
}

bool verify_snapshot(const SaveSnapshot& snapshot)
{
    SaveFileIdentity current;
    return query_save_identity(snapshot.file, snapshot.identity.path.c_str(), current) &&
        same_identity_metadata(snapshot.identity, current);
}

SaveSnapshotPtr resolve_save_snapshot(pcstr savedGameName)
{
    string_path fileName;
    CSavedGameWrapper::saved_game_full_name(savedGameName, fileName, SAVE_EXTENSION);
    bool missing = false;
    SaveSnapshotPtr snapshot = open_save_snapshot(fileName, false, &missing);
    if (snapshot || !missing)
        return snapshot;

    CSavedGameWrapper::saved_game_full_name(savedGameName, fileName, SAVE_EXTENSION_LEGACY);
    snapshot = open_save_snapshot(fileName, false, &missing);
    if (!snapshot && !missing)
        return {};
    return snapshot;
}

PreparedSavePtr decode_prepared_save(xr_string savedGameName, SaveSnapshotPtr snapshot)
{
    auto result = std::make_shared<PreparedSaveData>();
    result->name = std::move(savedGameName);
    result->snapshot = snapshot;
    result->identity = snapshot->identity;

    if (!ensure_signature(*snapshot))
        return result;
    result->identity = snapshot->identity;
    if (SavedWorld::Packed world;
        SavedWorld::open({snapshot->data, static_cast<size_t>(snapshot->identity.fileSize)}, world))
    {
        result->metadata = {world.size, world.saveId, world.protectedEnd};
        result->source = std::make_unique_for_overwrite<u8[]>(world.size);
        if (!SavedWorld::unpack(world, result->source.get()))
            result->source.reset();
    }
    if (!result->source)
    {
        result->status = PreparedSaveData::Status::Invalid;
        return result;
    }

    if (!verify_snapshot(*snapshot))
    {
        result->source.reset();
        result->status = PreparedSaveData::Status::Stale;
        return result;
    }

    SaveSnapshotPtr current = open_save_snapshot(snapshot->identity.path.c_str(), false);
    if (!current || (!current->identity.strong && !ensure_signature(*current)) ||
        !same_identity(snapshot->identity, current->identity))
    {
        result->source.reset();
        result->status = PreparedSaveData::Status::Stale;
        return result;
    }

    result->status = PreparedSaveData::Status::Ready;
    return result;
}

std::shared_future<PreparedSavePtr> request_prepared_save(pcstr savedGameName)
{
    if (!savedGameName || !savedGameName[0])
        return {};
    SaveSnapshotPtr snapshot = resolve_save_snapshot(savedGameName);
    if (!snapshot || (!snapshot->identity.strong && !ensure_signature(*snapshot)))
        return {};
    const SaveFileIdentity identity = snapshot->identity;

    std::shared_future<PreparedSavePtr> stale;
    for (;;)
    {
        std::unique_lock lock(preparedSaveMutex);
        preparedSaveCondition.wait(lock, [] { return !preparedSaveReplacing; });
        if (preparedSaveFuture.valid() && preparedSaveIdentityValid &&
            same_identity(preparedSaveIdentity, identity))
        {
            return preparedSaveFuture;
        }

        preparedSaveReplacing = true;
        stale = std::move(preparedSaveFuture);
        preparedSaveIdentity = {};
        preparedSaveIdentityValid = false;
        break;
    }

    if (stale.valid())
        stale.wait();
    stale = {};

    std::shared_future<PreparedSavePtr> next;
    try
    {
        const xr_string requestedName = savedGameName;
        next = std::async(std::launch::async,
            [requestedName, snapshot] { return decode_prepared_save(requestedName, snapshot); }).share();
    }
    catch (...)
    {
        {
            std::lock_guard lock(preparedSaveMutex);
            preparedSaveReplacing = false;
        }
        preparedSaveCondition.notify_all();
        throw;
    }

    {
        std::lock_guard lock(preparedSaveMutex);
        preparedSaveFuture = next;
        preparedSaveIdentity = identity;
        preparedSaveIdentityValid = true;
        preparedSaveReplacing = false;
    }
    preparedSaveCondition.notify_all();
    return next;
}

void evict_prepared_save(const SaveFileIdentity& identity)
{
    std::lock_guard lock(preparedSaveMutex);
    if (!preparedSaveReplacing && preparedSaveIdentityValid && same_identity(preparedSaveIdentity, identity))
    {
        preparedSaveFuture = {};
        preparedSaveIdentity = {};
        preparedSaveIdentityValid = false;
    }
}

PreparedSavePtr get_prepared_save_with_retry(pcstr savedGameName)
{
    for (u32 attempt = 0; attempt != 2; ++attempt)
    {
        std::shared_future<PreparedSavePtr> pending = request_prepared_save(savedGameName);
        if (!pending.valid())
        {
            std::this_thread::yield();
            continue;
        }

        PreparedSavePtr prepared = pending.get();
        if (!prepared || prepared->status == PreparedSaveData::Status::Invalid ||
            prepared->status == PreparedSaveData::Status::Ready)
        {
            return prepared;
        }

        evict_prepared_save(prepared->identity);
        pending = {};
        prepared.reset();
        std::this_thread::yield();
    }
    return {};
}
}

bool CSavedGameWrapper::recover_interrupted_transactions()
{
    if (CALifeStorageManager::save_capture_active())
        return true;
    CALifeStorageManager::wait_for_pending_saves();
    const SaveFiles::Swept swept = SaveFiles::settle_folder(FS.get_path("$game_saves$")->m_Path);
    if (swept.settled)
        refresh_save_list();
    return !swept.stuck;
}

bool CSavedGameWrapper::recover_interrupted_save(LPCSTR saved_game_name)
{
    if (CALifeStorageManager::save_capture_active())
        return true;
    CALifeStorageManager::wait_for_pending_saves();

    bool settled = false;
    for (const pcstr extension : {SAVE_EXTENSION, SAVE_EXTENSION_LEGACY})
    {
        string_path file_name;
        switch (SaveFiles::settle(SaveFiles::Names(saved_game_full_name(saved_game_name, file_name, extension))))
        {
        case SaveFiles::Settled::Nothing: break;
        case SaveFiles::Settled::Stuck: return false;
        default: settled = true;
        }
    }
    if (settled)
        refresh_save_list();
    return true;
}

void CSavedGameWrapper::begin_async_load(LPCSTR saved_game_name)
{
    if (!saved_game_name || !saved_game_name[0])
        return;
    if (CALifeStorageManager::save_capture_active())
        return;
    if (!recover_interrupted_save(saved_game_name))
        return;
    request_prepared_save(saved_game_name);
}

bool CSavedGameWrapper::consume_async_load(
    LPCSTR saved_game_name, xr_vector<u8>& source_data, SaveMetadata& metadata)
{
    u64 sourceFileSize = 0;
    u32 sourceFileChecksum = 0;
    return consume_async_load(
        saved_game_name, source_data, metadata, sourceFileSize, sourceFileChecksum);
}

bool CSavedGameWrapper::consume_async_load(LPCSTR saved_game_name, xr_vector<u8>& source_data,
    SaveMetadata& metadata, u64& source_file_size, u32& source_file_checksum)
{
    PreparedSource preparedSource;
    if (!consume_async_load(
            saved_game_name, preparedSource, metadata, source_file_size, source_file_checksum))
    {
        return false;
    }
    source_data.assign(preparedSource.data, preparedSource.data + preparedSource.size);
    return true;
}

bool CSavedGameWrapper::consume_async_load(LPCSTR saved_game_name, PreparedSource& source_data,
    SaveMetadata& metadata, u64& source_file_size, u32& source_file_checksum)
{
    return consume_prepared_load(
               saved_game_name, source_data, metadata, source_file_size, source_file_checksum) ==
        PreparedLoadResult::Ready;
}

CSavedGameWrapper::PreparedLoadResult CSavedGameWrapper::consume_prepared_load(LPCSTR saved_game_name,
    PreparedSource& source_data, SaveMetadata& metadata, u64& source_file_size, u32& source_file_checksum)
{
    source_data = {};
    for (u32 attempt = 0; attempt != 3; ++attempt)
    {
        std::shared_future<PreparedSavePtr> pending = request_prepared_save(saved_game_name);
        if (!pending.valid())
            continue;

        PreparedSavePtr prepared = pending.get();
        if (!prepared)
            continue;
        if (prepared->name != saved_game_name)
        {
            evict_prepared_save(prepared->identity);
            pending = {};
            prepared.reset();
            continue;
        }
        if (prepared->status == PreparedSaveData::Status::Invalid)
            return PreparedLoadResult::Invalid;
        if (prepared->status != PreparedSaveData::Status::Ready || !prepared->source ||
            !prepared->snapshot || !verify_snapshot(*prepared->snapshot))
        {
            evict_prepared_save(prepared->identity);
            pending = {};
            prepared.reset();
            continue;
        }

        bool compatibilityLease = false;
        SaveSnapshotPtr pathGuard = open_save_snapshot(prepared->identity.path.c_str(), true);
        if (!pathGuard)
        {
            // The prepared handle still pins immutable bytes when another process blocks delete-share denial.
            pathGuard = open_save_snapshot(prepared->identity.path.c_str(), false);
            if (pathGuard)
                compatibilityLease = true;
        }
        if (!pathGuard || (!pathGuard->identity.strong && !ensure_signature(*pathGuard)) ||
            !same_identity(prepared->identity, pathGuard->identity))
        {
            evict_prepared_save(prepared->identity);
            pending = {};
            prepared.reset();
            continue;
        }

        // Handle-backed snapshots keep every later reader bound to one verified save group.
        std::array<SaveSnapshotPtr, 3> companionGuards;
        const std::array<pcstr, 3> companionExtensions{
            {".scoc", ".scoc.bak", SaveExtensionContainer::extension}};
        bool companionsAvailable = true;
        for (size_t index = 0; index != companionExtensions.size(); ++index)
        {
            std::filesystem::path companionPath(prepared->identity.path);
            companionPath.replace_extension(companionExtensions[index]);
            bool missing = false;
            companionGuards[index] = open_save_snapshot(companionPath.string().c_str(), true, &missing);
            if (!companionGuards[index] && !missing)
            {
                companionGuards[index] = open_save_snapshot(companionPath.string().c_str(), false);
                if (!companionGuards[index])
                {
                    companionsAvailable = false;
                    break;
                }
                compatibilityLease = true;
            }
        }
        if (companionsAvailable)
        {
            for (const SaveSnapshotPtr& companion : companionGuards)
            {
                if (companion && companion->identity.fileSize && !companion->map())
                {
                    companionsAvailable = false;
                    break;
                }
            }
        }
        if (!companionsAvailable)
        {
            evict_prepared_save(prepared->identity);
            pending = {};
            prepared.reset();
            continue;
        }

        auto lifetime = std::make_shared<PreparedLeaseState>();
        lifetime->prepared = prepared;
        lifetime->pathGuard = std::move(pathGuard);
        lifetime->companionGuards = std::move(companionGuards);

        if (compatibilityLease)
        {
            Msg("! Save group '%s' is in use by another process; using verified compatibility snapshots",
                saved_game_name);
        }

        evict_prepared_save(prepared->identity);
        pending = {};
        source_data.data = prepared->source.get();
        source_data.size = prepared->metadata.sourceSize;
        source_data.path = prepared->identity.path.c_str();
        const auto exposeCompanion = [](PreparedCompanion& destination, const SaveSnapshotPtr& snapshot)
        {
            if (!snapshot)
                return;
            destination.data = snapshot->data;
            destination.size = static_cast<size_t>(snapshot->identity.fileSize);
            destination.present = true;
        };
        exposeCompanion(source_data.custom, lifetime->companionGuards[0]);
        exposeCompanion(source_data.customBackup, lifetime->companionGuards[1]);
        exposeCompanion(source_data.extensions, lifetime->companionGuards[2]);
        source_data.lifetime = std::move(lifetime);
        metadata = prepared->metadata;
        source_file_size = prepared->identity.signature.size;
        source_file_checksum = prepared->identity.signature.checksum;
        return PreparedLoadResult::Ready;
    }
    return PreparedLoadResult::Unavailable;
}

pcstr CSavedGameWrapper::saved_game_full_name(pcstr saved_game_name, string_path& result, pcstr extension)
{
    string_path temp;
    strconcat(sizeof(temp), temp, saved_game_name, extension);
    FS.update_path(result, "$game_saves$", temp);
    return (result);
}

bool CSavedGameWrapper::saved_game_exist(LPCSTR saved_game_name)
{
    if (CALifeStorageManager::save_capture_active())
    {
        string_path fileName;
        return FS.exist(saved_game_full_name(saved_game_name, fileName, SAVE_EXTENSION)) ||
            FS.exist(saved_game_full_name(saved_game_name, fileName, SAVE_EXTENSION_LEGACY));
    }
    if (!recover_interrupted_save(saved_game_name))
        return false;

    string_path file_name;
    if (FS.exist(saved_game_full_name(saved_game_name, file_name, SAVE_EXTENSION)))
        return true;
    if (FS.exist(saved_game_full_name(saved_game_name, file_name, SAVE_EXTENSION_LEGACY)))
        return true;
    return valid_saved_game(saved_game_name);
}

bool CSavedGameWrapper::valid_saved_game(LPCSTR saved_game_name)
{
    if (!recover_interrupted_save(saved_game_name))
        return false;
    string_path file_name;
    if (!find_world(saved_game_name, file_name))
        return false;
    const PreparedSavePtr prepared = get_prepared_save_with_retry(saved_game_name);
    return prepared && prepared->status == PreparedSaveData::Status::Ready;
}

namespace
{
// The game graph of a spawn file: the running game's own, or one read for the list of saves and kept for its next line - the
// file is a hundred megabytes. null: there is no such file, or it holds no graph.
const CGameGraph* spawn_graph(pcstr spawn_name)
{
    if (ai().get_alife() && ai().get_game_graph() && ai().alife().spawns().get_spawn_name() == spawn_name)
        return &ai().game_graph();

    static xr_string graph_name;
    static std::unique_ptr<CGameGraph> graph;
    if (graph && graph_name == spawn_name)
        return graph.get();

    string_path file_name;
    if (!FS.exist(file_name, "$game_spawn$", spawn_name, ".spawn"))
        return nullptr;
    IReader* file = FS.r_open(file_name);
    if (!file)
        return nullptr;
    graph.reset();
    if (IReader* chunk = file->open_chunk(4))
    {
        graph = std::make_unique<CGameGraph>(*chunk, nullptr);
        graph_name = spawn_name;
        chunk->close();
    }
    FS.r_close(file);
    return graph.get();
}
} // namespace

CSavedGameWrapper::CSavedGameWrapper(LPCSTR saved_game_name)
{
    R_ASSERT3(recover_interrupted_save(saved_game_name),
        "Cannot recover interrupted saved game ", saved_game_name);

    string_path file_name;
    saved_game_full_name(saved_game_name, file_name, SAVE_EXTENSION);
    if (!FS.exist(file_name))
        saved_game_full_name(saved_game_name, file_name, SAVE_EXTENSION_LEGACY);

    R_ASSERT3(FS.exist(file_name), "There is no saved game ", saved_game_name);

    PreparedSavePtr prepared = get_prepared_save_with_retry(saved_game_name);
    if (!prepared || prepared->status != PreparedSaveData::Status::Ready)
    {
        CALifeTimeManager time_manager(alife_section);
        m_game_time = time_manager.game_time();
        m_actor_health = 1.f;
        m_level_id = _LEVEL_ID(-1);
        m_level_name = "";
        return;
    }

    const u32 source_count = static_cast<u32>(prepared->metadata.sourceSize);
    IReader reader(prepared->source.get(), source_count);

    {
        CALifeTimeManager time_manager(alife_section);
        time_manager.load(reader);
        m_game_time = time_manager.game_time();
    }

    {
        R_ASSERT2(reader.find_chunk(OBJECT_CHUNK_DATA), "Can't find chunk OBJECT_CHUNK_DATA!");
        [[maybe_unused]] u32 count = reader.r_u32();
        VERIFY(count > 0);
        CSE_ALifeDynamicObject* object = CALifeObjectRegistry::get_object(reader);
        VERIFY(object->ID == 0);
        CSE_ALifeCreatureActor* actor = smart_cast<CSE_ALifeCreatureActor*>(object);
        VERIFY(actor);

        m_actor_health = actor->get_health();

        IReader* chunk = reader.open_chunk(SPAWN_CHUNK_DATA);
        R_ASSERT2(chunk, "Spawn version mismatch - REBUILD SPAWN!");

        string_path spawn_file_name;
        {
            IReader* sub_chunk = chunk->open_chunk(0);
            if (!sub_chunk)
            {
                chunk->close();
                F_entity_Destroy(object);
                m_level_id = _LEVEL_ID(-1);
                m_level_name = "";
                return;
            }
            sub_chunk->r_stringZ(spawn_file_name, sizeof(spawn_file_name));
            sub_chunk->close();
        }

        chunk->close();

        if (const CGameGraph* graph = spawn_graph(spawn_file_name))
        {
            m_level_id = graph->vertex(object->m_tGraphID)->level_id();
            if (graph->header().level_exist(m_level_id))
                m_level_name = graph->header().level(m_level_id).name();
            else
                m_level_name = StringTable().translate("ui_st_error");
        }
        else
        {
            m_level_id = _LEVEL_ID(-1);
            m_level_name = "";
        }
        F_entity_Destroy(object);
    }

}
