////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_storage_manager.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator storage manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/alife_storage_manager.h"
#include "alife/alife_simulator_header.h"
#include "alife/alife_time_manager.h"
#include "alife/alife_spawn_registry.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_object_snapshot.h"
#include "alife/alife_graph_registry.h"
#include "alife/alife_group_registry.h"
#include "alife/alife_registry_container.h"
#include "alife/xrServer.h"
#include "object/Level.h"
#include "alife/saved_game_wrapper.h"
#include "base/save_extension_container.h"
#include "alife/save_extension_gameplay.h"
#include "alife/xms_game.h"
#include "alife/save_files.h"
#include "alife/save_catalog.h"
#include "alife/saved_group.h"
#include "alife/saved_world.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrCore/Threading/ThreadUtil.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/DiskFiles.h"
#include "xrCore/Hitches.h"
#include "interface/MainMenu.h"
#include "xrInterface/Views/Hud/UISaveIndicator.h"

#include <array>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <span>
#include <vector>
#include "alife/alife_simulator_base.h"
#include "base/object_ids.h"
#include "object/script_game_object.h"
#include "xrEngine/IGame_Level.h"
#include "base/alife_space.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "xrCore/Threading/OwnThread.h"

using namespace ALife;

extern string_path g_last_saved_game;

// A save as it was taken, for the thread that writes it.
struct AsyncSaveJob
{
    std::string saveName;
    std::string finalName;
    // The world is what the three hold, one after another.
    std::unique_ptr<CMemoryWriter> head;
    std::unique_ptr<ALifeObjectSnapshot> objects;
    std::unique_ptr<CMemoryWriter> tail;
    // What the scripts keep: these bytes, or a draft their storage script has written itself.
    std::vector<u8> customData;
    SaveExtensionContainer::ChunkSnapshot extensionBase;
    SaveExtensionGameplay::ChunkMutationList extensionMutations;
    u64 saveId{};
    bool customDataExpected{};
    bool customDraftWritten{};
    bool showStatus{true};
    float captureMilliseconds{};
};

namespace
{
class DiagnosticOperation
{
public:
    explicit DiagnosticOperation(pcstr name) { CrashReporter::BeginOperation(name); }
    ~DiagnosticOperation() { CrashReporter::EndOperation(); }
};

struct AsyncSaveCompletion
{
    std::string saveName;
    std::string finalName;
    float captureMilliseconds{};
    float backgroundMilliseconds{};
    pcstr errorStage{};
    std::error_code error;
    bool showStatus{true};
    bool succeeded{};
};

AsyncSaveCompletion execute_save_job(AsyncSaveJob&& job)
{
    CTimer timer;
    timer.Start();

    AsyncSaveCompletion completion;
    completion.saveName = job.saveName;
    completion.finalName = job.finalName;
    completion.showStatus = job.showStatus;
    completion.captureMilliseconds = job.captureMilliseconds;

    const SaveFiles::Names names(job.finalName);
    const auto ended = [&](const pcstr failed_stage, const std::error_code error = {}) {
        completion.errorStage = failed_stage;
        completion.error = error;
        completion.succeeded = !failed_stage;
        completion.backgroundMilliseconds = timer.GetElapsed_sec() * 1000.f;
        return std::move(completion);
    };
    const auto failed = [&](const pcstr stage, const std::error_code error = {}) {
        SaveFiles::discard(names, job.saveId);
        return ended(stage, error);
    };
    // A draft goes to the disk while the next part of the save is made, and the commit waits for what is left of that.
    const auto write_draft = [&](const SaveFiles::Part part, const std::span<const Platform::Bytes> parts) {
        return SaveFiles::write_draft(names.draft(part, job.saveId), parts);
    };

    CMemoryWriter source;
    source.reserve(job.head->tell() + job.objects->size() + job.tail->tell());
    source.w(job.head->pointer(), job.head->tell());
    job.objects->write(source);
    source.w(job.tail->pointer(), job.tail->tell());
    job.objects.reset();
    const std::span<const u8> world(source.pointer(), source.tell());
    if (world.size() > SavedWorld::kMaxSize)
        return failed("validate save source size", std::make_error_code(std::errc::file_too_large));

    SaveExtensionContainer::Binding binding;
    binding.saveId = job.saveId;
    binding.sourceSize = static_cast<u32>(world.size());
    if (job.customDraftWritten)
    {
        xr_vector<u8> written;
        if (SaveFiles::read(names.draft(SaveFiles::Scripts, job.saveId), written) != SaveFiles::Read::Done)
            return failed("sign script save data", std::make_error_code(std::errc::io_error));
        binding.scoc = SaveExtensionContainer::make_signature(written);
    }
    else if (job.customDataExpected)
    {
        const std::array parts{Platform::bytes_of(job.customData)};
        if (const std::error_code error = write_draft(SaveFiles::Scripts, parts))
            return failed("write script save data", error);
        binding.scoc = SaveExtensionContainer::make_signature(job.customData);
    }

    const SavedWorld::File packed = SavedWorld::pack(world);
    const std::array worldParts{Platform::Bytes(packed)};
    if (const std::error_code error = write_draft(SaveFiles::World, worldParts))
        return failed("write save data", error);
    if (!SavedWorld::holds(packed, world))
        return failed("compression validation");
    binding.compressedSize = static_cast<u32>(packed.size - SavedWorld::kHeaderSize);
    binding.scop = SaveExtensionContainer::make_signature(packed);

    SaveExtensionContainer::ChunkList extensionChunks;
    if (job.extensionBase)
        extensionChunks = *job.extensionBase;
    if (!SaveExtensionGameplay::apply_mutations(extensionChunks, std::move(job.extensionMutations)))
        return failed("merge save extensions");
    xr_vector<u8> sidecar;
    if (!SaveExtensionContainer::build(binding, extensionChunks, sidecar))
        return failed("encode save extensions");
    const std::array sidecarParts{Platform::bytes_of(sidecar)};
    if (const std::error_code error = write_draft(SaveFiles::Extension, sidecarParts))
        return failed("write save extensions", error);

    if (const std::error_code error = SaveFiles::commit(names, {job.saveId, job.customDataExpected}))
        return ended("commit save files", error);
    return ended(nullptr);
}

class AsyncSaveCoordinator final
{
public:
    AsyncSaveCoordinator()
    {
        worker = Threading::RunThread("Async save writer", [this] { worker_main(); });
    }

    ~AsyncSaveCoordinator()
    {
        wait();
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        workAvailable.notify_one();
        worker.join();
    }

    void enqueue(AsyncSaveJob&& job)
    {
        {
            std::lock_guard lock(mutex);
            jobs.emplace_back(std::move(job));
        }
        workAvailable.notify_one();
    }

    void wait()
    {
        std::unique_lock lock(mutex);
        idle.wait(lock, [this] { return jobs.empty() && !active; });
    }

    bool busy()
    {
        std::lock_guard lock(mutex);
        return !jobs.empty() || active || !completions.empty();
    }

    std::deque<AsyncSaveCompletion> take_completions()
    {
        std::lock_guard lock(mutex);
        std::deque<AsyncSaveCompletion> result;
        result.swap(completions);
        return result;
    }

private:
    void worker_main()
    {
        for (;;)
        {
            AsyncSaveJob job;
            {
                std::unique_lock lock(mutex);
                workAvailable.wait(lock, [this] { return stopping || !jobs.empty(); });
                if (stopping && jobs.empty())
                    return;

                job = std::move(jobs.front());
                jobs.pop_front();
                active = true;
            }

            AsyncSaveCompletion completion = execute_save_job(std::move(job));

            {
                std::lock_guard lock(mutex);
                completions.emplace_back(std::move(completion));
                active = false;
            }
            idle.notify_all();
        }
    }

private:
    std::mutex mutex;
    std::condition_variable workAvailable;
    std::condition_variable idle;
    std::deque<AsyncSaveJob> jobs;
    std::deque<AsyncSaveCompletion> completions;
    bool active{};
    bool stopping{};
    Threading::OwnThread worker;
};

AsyncSaveCoordinator& async_save_coordinator()
{
    static AsyncSaveCoordinator coordinator;
    return coordinator;
}

CALifeStorageManager* activeStorageManager{};
thread_local bool saveCaptureScopeActive{};

class SaveCaptureScope final
{
public:
    SaveCaptureScope() { saveCaptureScopeActive = true; }
    ~SaveCaptureScope() { saveCaptureScopeActive = false; }
};

// the save indicator shows how a save the player was meant to see went
void show_save_status(bool succeeded)
{
    if (g_pGamePersistent && MainMenu())
        MainMenu()->SaveIndicator().Finish(succeeded);
}

// What the scripts keep of their own for the save. False when they could not say it.
bool capture_script_data(luabind::functor<luabind::object>& captureSave, AsyncSaveJob& job)
{
    const luabind::object data = captureSave(job.saveName.c_str());
    lua_State* lua = data.interpreter();
    if (!lua)
        return false;

    data.push(lua);
    size_t size = 0;
    const bool absent = lua_isnil(lua, -1);
    const char* bytes = lua_type(lua, -1) == LUA_TSTRING ? lua_tolstring(lua, -1, &size) : nullptr;
    if (bytes)
        job.customData.assign(bytes, bytes + size);
    job.customDataExpected = bytes;
    lua_pop(lua, 1);
    return bytes || absent;
}

// A storage script that writes its file itself, over the last save's: that one is put aside meanwhile, and what the
// script wrote becomes the file of the save being taken.
bool capture_script_file(pcstr saveIdText, AsyncSaveJob& job)
{
    // A save that is still being written holds the same files.
    async_save_coordinator().wait();

    const SaveFiles::Names names(job.finalName);
    if (const std::error_code error = SaveFiles::lend_scripts(names, job.saveId))
    {
        Msg("! The last script save data cannot be kept (system error %d)", error.value());
        return false;
    }

    luabind::functor<void> beforeSave;
    if (GEnv.ScriptEngine->functor("alife_storage_manager.CALifeStorageManager_before_save", beforeSave))
        beforeSave(job.saveName.c_str(), saveIdText);

    if (const std::error_code error = SaveFiles::take_scripts(names, job.saveId, job.customDraftWritten))
    {
        Msg("! The script save data cannot be taken over (system error %d)", error.value());
        return false;
    }
    job.customDataExpected = job.customDraftWritten;
    return true;
}

// Says why when not.
bool can_be_loaded(const SavedGroups::Group& group)
{
    using SavedGroups::Obstacle;
    const SaveFiles::Names names(group.path);
    switch (SavedGroups::obstacle(group))
    {
    case Obstacle::None: break;
    case Obstacle::Unreadable: Msg("! Cannot read saved game '%s'", group.path.c_str()); return false;
    case Obstacle::World:
        Msg("! Saved game version mismatch or saved game is corrupted [%s]", group.path.c_str());
        return false;
    case Obstacle::Scripts:
        Msg("! Cannot read custom save companion '%s'", names[SaveFiles::Scripts].c_str());
        return false;
    case Obstacle::Extension:
        Msg("! Cannot load save extensions '%s'", names[SaveFiles::Extension].c_str());
        return false;
    }

    string_path spawn;
    if (FS.exist(spawn, "$game_spawn$", group.spawn.c_str(), ".spawn"))
        return true;
    Msg("! Saved game '%s' is of the spawn file '%s', which this game does not have", group.path.c_str(),
        group.spawn.c_str());
    return false;
}
} // namespace

CALifeStorageManager::CALifeStorageManager(xrServer* server, LPCSTR section) : inherited(server, section)
{
    m_section = section;
    xr_strcpy(m_save_name, "");
    SaveExtensionContainer::clear_loaded_chunks();
}

CALifeStorageManager::~CALifeStorageManager()
{
    wait_for_pending_saves();
    if (activeStorageManager == this)
        activeStorageManager = nullptr;
}

bool CALifeStorageManager::process_saves()
{
    SavedGroups::rest();
    bool allSucceeded = !activeStorageManager || activeStorageManager->take_requested_save();

    auto completions = async_save_coordinator().take_completions();
    if (completions.empty())
        return allSucceeded;

    SaveCatalog::relist();
    for (const auto& completion : completions)
    {
        if (!completion.succeeded)
        {
            allSucceeded = false;
            Msg("! Asynchronous save transaction failed for '%s' during %s (system error %d); "
                "the previous save set was preserved",
                completion.saveName.c_str(), completion.errorStage, completion.error.value());
            if (completion.showStatus)
                show_save_status(false);
            continue;
        }

        Msg("* Game %s is successfully saved to file '%s' (capture %.3f ms, background %.3f ms)",
            completion.saveName.c_str(), completion.finalName.c_str(),
            completion.captureMilliseconds, completion.backgroundMilliseconds);
        CrashReporter::SetSavePath(completion.finalName.c_str());
        SaveCatalog::changed(std::string(LastNameStem(completion.saveName)));
        if (completion.showStatus)
            show_save_status(true);

        if (GEnv.ScriptEngine)
        {
            luabind::functor<void> afterSave;
            if (GEnv.ScriptEngine->functor("alife_storage_manager.CALifeStorageManager_save", afterSave))
                afterSave(completion.saveName.c_str());
        }
    }
    return allSucceeded;
}

bool CALifeStorageManager::wait_for_pending_saves()
{
    if (saveCaptureScopeActive)
        return false;

    bool requestsSucceeded = true;
    while (activeStorageManager && !activeStorageManager->m_save_requests.empty())
    {
        if (!g_pGameLevel)
        {
            Msg("! Discarded %zu pending save request(s) because the game level is unavailable",
                activeStorageManager->m_save_requests.size());
            activeStorageManager->m_save_requests.clear();
            requestsSucceeded = false;
            break;
        }
        requestsSucceeded = activeStorageManager->take_requested_save() && requestsSucceeded;
    }
    async_save_coordinator().wait();
    return process_saves() && requestsSucceeded;
}

bool CALifeStorageManager::save_capture_active() { return saveCaptureScopeActive; }

bool CALifeStorageManager::save_in_flight()
{
    return saveCaptureScopeActive || (activeStorageManager && !activeStorageManager->m_save_requests.empty()) ||
        async_save_coordinator().busy();
}

bool CALifeStorageManager::take_requested_save()
{
    if (saveCaptureScopeActive || m_save_requests.empty() || !g_pGameLevel)
        return true;

    const SaveCaptureScope captureScope;
    CTimer capture;
    capture.Start();
    const SaveRequest request = std::move(m_save_requests.front());
    m_save_requests.pop_front();
    {
        // What the level's objects know of themselves reaches their server objects first. (Their states go once a second
        // otherwise: a box of rounds would be saved as full as it was before the magazine was filled from it.)
        const Hitches::Scope work(Hitches::Work::Save, "the objects of the level");
        Level().StatesToServer();
        Level().ClientSave();
    }
    return take_save(request.name.c_str(), request.update_name, request.show_status, capture);
}

bool CALifeStorageManager::save(LPCSTR save_name, bool update_name, bool show_status)
{
    if (saveCaptureScopeActive)
    {
        Msg("! Reentrant save capture request was rejected");
        return false;
    }
    const SaveCaptureScope captureScope;
    CTimer capture;
    capture.Start();
    return take_save(save_name, update_name, show_status, capture);
}

bool CALifeStorageManager::take_save(
    LPCSTR save_name_no_check, bool update_name, bool show_status, const CTimer& capture)
{
    const DiagnosticOperation operation("save_game");
    pcstr gameSaveExtension = SAVE_EXTENSION;

    LPCSTR game_saves_path = FS.get_path("$game_saves$")->m_Path;

    std::error_code directoryError;
    const std::filesystem::path saveDirectory = DiskPath(game_saves_path);
    if ((!std::filesystem::exists(saveDirectory, directoryError) &&
            !std::filesystem::create_directories(saveDirectory, directoryError)) ||
        directoryError || !std::filesystem::is_directory(saveDirectory, directoryError))
    {
        const std::error_code error =
            directoryError ? directoryError : std::make_error_code(std::errc::not_a_directory);
        Msg("! Cannot prepare the save directory (system error %d)", error.value());
        if (show_status)
            show_save_status(false);
        return false;
    }

    string_path save_name;
    xr_strncpy(save_name, sizeof(save_name), save_name_no_check ? save_name_no_check : "",
        sizeof(save_name) - 5 - xr_strlen(gameSaveExtension) - xr_strlen(game_saves_path));

    xr_strcpy(g_last_saved_game, save_name);

    string_path saveBackup;
    xr_strcpy(saveBackup, m_save_name);
    if (save_name[0])
        strconcat(sizeof(m_save_name), m_save_name, save_name, gameSaveExtension);
    else if (!m_save_name[0])
    {
        Log("There is no file name specified!");
        return false;
    }

    AsyncSaveJob job;
    job.saveName = m_save_name;
    job.showStatus = show_status;
    const bool taken = capture_world(job, capture);
    if (!update_name || !taken)
        xr_strcpy(m_save_name, saveBackup);
    if (!taken)
    {
        if (job.customDraftWritten)
            SaveFiles::discard(SaveFiles::Names(job.finalName), job.saveId);
        if (show_status)
            show_save_status(false);
        return false;
    }
    async_save_coordinator().enqueue(std::move(job));
    activeStorageManager = this;
    return true;
}

// Everything of a save, as it is at this moment: no frame passes and no script runs between two parts of it but the ones
// that are asked for theirs. The clock runs since the save began to hold the frame up.
bool CALifeStorageManager::capture_world(AsyncSaveJob& job, const CTimer& capture)
{
    const Hitches::Scope work(Hitches::Work::Save, job.saveName.c_str());
    float previous = 0.f;
    const auto stage = [&] {
        const float now = capture.GetElapsed_sec() * 1000.f;
        return now - std::exchange(previous, now);
    };
    const float level = stage();

    job.saveId = static_cast<u64>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    string32 saveIdText;
    xr_sprintf(saveIdText, "%016llx", static_cast<unsigned long long>(job.saveId));
    string_path finalName;
    FS.update_path(finalName, "$game_saves$", job.saveName.c_str());
    job.finalName = finalName;

    luabind::functor<luabind::object> captureSave;
    const bool scriptsCaptured =
        GEnv.ScriptEngine->functor("alife_storage_manager.CALifeStorageManager_capture_save", captureSave) ?
        capture_script_data(captureSave, job) :
        capture_script_file(saveIdText, job);
    if (!scriptsCaptured)
    {
        Msg("! Script save capture failed for '%s'; the previous save set was preserved", job.saveName.c_str());
        return false;
    }
    const float scripts = stage();
    XmsGame::AskScriptsForState();
    const float quests = stage();

    job.head = std::make_unique<CMemoryWriter>();
    header().save(*job.head);
    time_manager().save(*job.head);
    spawns().save(*job.head);

    XmsSaves::BeginCapture(job.saveId);
    job.objects = std::make_unique<ALifeObjectSnapshot>(objects());
    const float world = stage();

    job.tail = std::make_unique<CMemoryWriter>();
    registry().save(*job.tail);

    job.extensionBase = SaveExtensionContainer::snapshot_loaded_chunks();
    if (!SaveExtensionGameplay::capture(objects(), job.extensionMutations))
    {
        Msg("! Save-extension capture failed for '%s'; the previous save set was preserved", job.saveName.c_str());
        return false;
    }
    const float rest = stage();

    job.captureMilliseconds = previous;
    Msg("* Game %s is taken in %.1f ms: the level %.1f ms, scripts %.1f ms, quests of modules %.1f ms, %u objects %.1f ms "
        "(%u by scripts and modules), the rest %.1f ms",
        job.saveName.c_str(), previous, level, scripts, quests, job.objects->count(), world, job.objects->scripted(), rest);
    return true;
}

void CALifeStorageManager::load(void* buffer, const u32& buffer_size, LPCSTR file_name, u64 save_id,
    bool custom_present, std::span<const u8> custom_data,
    bool custom_backup_present, std::span<const u8> custom_backup_data)
{
    CTimer timer;
    timer.Start();
    float previous = 0.f;
    const auto stage = [&] {
        const float now = timer.GetElapsed_sec() * 1000.f;
        return now - std::exchange(previous, now);
    };

    string32 saveIdText;
    xr_sprintf(saveIdText, "%016llx", static_cast<unsigned long long>(save_id));

    luabind::functor<void> funct;
    if (GEnv.ScriptEngine->functor("alife_storage_manager.CALifeStorageManager_load", funct))
    {
        const auto makeLuaString = [](std::span<const u8> contents)
        {
            if (contents.empty())
                return luabind::string{};
            return luabind::string(reinterpret_cast<const char*>(contents.data()), contents.size());
        };
        const luabind::string customData = makeLuaString(custom_data);
        const luabind::string customBackupData = makeLuaString(custom_backup_data);
        funct(file_name, static_cast<pcstr>(saveIdText), custom_present, customData,
            custom_backup_present, customBackupData);
    }
    const float scripts = stage();

    IReader source(buffer, buffer_size);
    header().load(source);
    time_manager().load(source);
    spawns().load(source, file_name);
    graph().on_load();
    const float base = stage();
    const u32 left_out = objects().load(source);
    // XMS: every placeholder gives way to the object it stands for, or keeps its id for an absent module
    XmsSaves::OnObjectsLoaded(objects());

    // What a left out object held names an owner that is not there: it goes too, before anything is registered.
    if (left_out)
        if (const u32 pruned = objects().remove_orphans())
            Msg("! XMS: pruned %u child object(s) of skipped parents", pruned);
    const float world = stage();

    VERIFY(can_register_objects());
    can_register_objects(false);

    for (auto& object : objects().objects())
    {
        ALife::_OBJECT_ID id = object.second->ID;
        object.second->ID = server().PerformIDgen(id);
        VERIFY(id == object.second->ID);
        register_object(object.second, false);
    }
    server().Ids().HandOutLast(SaveExtensionGameplay::given_back_ids());
    const float registered = stage();

    registry().load(source);
    XmsSaves::OnRegistriesLoaded(registry());

    if (const size_t forgotten = registry().compact(objects()))
        Msg("* %zu records of objects that are gone, of the oldest news and of repeated tasks were dropped", forgotten);

    // XMS: a module updated since this save was written has its new spawn
    // vertices composed (spawns().load above runs the composer on this path
    // too) but no objects. Instantiate what this playthrough never applied -
    // still inside the deferred-on_register window, so the new objects join
    // the uniform on_register pass below exactly like on a new game.
    XmsGame::LateSpawnCompose(*this);
    const float registries = stage();

    can_register_objects(true);

    for (auto& object : objects().objects())
        object.second->on_register();
    const float told = stage();
    Msg("* The world is loaded in %.1f ms: scripts %.1f ms, spawns and graph %.1f ms, objects %.1f ms, their registration "
        "%.1f ms, registries %.1f ms, on_register %.1f ms",
        previous, scripts, base, world, registered, registries, told);

    if (!g_pGameLevel)
        return;

	//Neloreck: For consistency with before/after save callbacks.
    luabind::functor<void> funct2;
    if (GEnv.ScriptEngine->functor("alife_storage_manager.CALifeStorageManager_after_load", funct2))
        funct2(file_name);
	//-Neloreck
}

bool CALifeStorageManager::validate_load_companions(LPCSTR save_name)
{
    const auto group = SavedGroups::get(save_name);
    return group && can_be_loaded(*group);
}

bool CALifeStorageManager::load(LPCSTR save_name_no_check)
{
    const DiagnosticOperation operation("load_game");
    if (saveCaptureScopeActive)
    {
        Msg("! Reentrant game load request was rejected during save capture");
        return false;
    }
    wait_for_pending_saves();
    if (!CSavedGameWrapper::settle(save_name_no_check))
    {
        Msg("! Cannot recover the interrupted save transaction for '%s'", save_name_no_check);
        return false;
    }

    pcstr gameSaveExtension = SAVE_EXTENSION;

    LPCSTR game_saves_path = FS.get_path("$game_saves$")->m_Path;

    string_path save_name;
    xr_strncpy(save_name, sizeof(save_name), save_name_no_check ? save_name_no_check : "",
        sizeof(save_name) - 5 - xr_strlen(gameSaveExtension) - xr_strlen(game_saves_path));

    CTimer timer;
    timer.Start();

    string_path saveBackup;
    xr_strcpy(saveBackup, m_save_name);
    if (!save_name[0])
    {
        if (!xr_strlen(m_save_name))
        {
            Log("There is no file name specified!");
            return false;
        }
    }
    else
    {
        strconcat(sizeof(m_save_name), m_save_name, save_name, gameSaveExtension);
    }

    string_path requestedSaveName;
    if (save_name[0])
        xr_strcpy(requestedSaveName, save_name);
    else
        xr_strcpy(requestedSaveName, std::string(LastNameStem(m_save_name)).c_str());

    string_path file_name;
    if (const std::string found = SavedGroups::find(requestedSaveName); !found.empty())
        xr_strcpy(file_name, found.c_str());
    else
        FS.update_path(file_name, "$game_saves$", m_save_name);

    string_path previous_report_save{};
    if (*saveBackup)
        FS.update_path(previous_report_save, "$game_saves$", saveBackup);

    // Keep the attempted save available to the crash handler, but restore the active save after a normal load failure.
    struct ReportSaveGuard
    {
        string_path previous{};
        bool loaded{};

        ReportSaveGuard(pcstr oldPath, pcstr newPath)
        {
            xr_strcpy(previous, oldPath ? oldPath : "");
            CrashReporter::SetSavePath(newPath);
        }

        ~ReportSaveGuard()
        {
            if (!loaded)
                CrashReporter::SetSavePath(previous);
        }
    } reportSave(previous_report_save, file_name);

    xr_strcpy(g_last_saved_game, requestedSaveName);

    const std::shared_ptr<SavedGroups::Group> group = SavedGroups::take(requestedSaveName);
    if (!group || !can_be_loaded(*group))
    {
        if (!group)
            Msg("! There is no saved game [%s]", file_name);
        xr_strcpy(m_save_name, saveBackup);
        return false;
    }

    xr_strcpy(file_name, group->path.c_str());
    const std::string canonicalFileName(LastName(file_name));
    const std::string activeSaveExtension = canonicalFileName.substr(LastNameStem(file_name).size());
    xr_strcpy(m_save_name, canonicalFileName.c_str());
    CrashReporter::SetSavePath(file_name);

    string512 temp;
    strconcat(temp, StringTable().translate("st_loading_saved_game").c_str(),
        " \"", requestedSaveName, activeSaveExtension.c_str(), "\"");

    g_pGamePersistent->LoadTitle(temp);

    const std::string sidecarPath = SaveFiles::Names(group->path)[SaveFiles::Extension];
    const pcstr sidecarName = sidecarPath.c_str();
    const bool belongs = group->belongs == SaveExtensionContainer::LoadResult::Valid;
    if (group->container.skippedChunks)
        Msg("! Ignored %u corrupted save-extension chunks in '%s'", group->container.skippedChunks, sidecarName);
    if (group->belongs == SaveExtensionContainer::LoadResult::SignatureMismatch)
        Msg("! Ignored stale save extensions in '%s'", sidecarName);
    SaveExtensionContainer::ChunkList loadedExtensionChunks = std::move(group->container.chunks);
    // XMS: what a module brought stays with the lineage the .scop carries, whatever game saved it last
    XmsSaves::ResolveLineage({group->world.get(), group->world_size}, sidecarName, group->extension.bytes, belongs,
        group->container.binding.saveId, loadedExtensionChunks);

    unload();
    reload(m_section);

    SaveExtensionGameplay::stage_chunks(loadedExtensionChunks);
    // XMS: module manifest diff + per-module blob snapshot
    XmsGame::OnSnapshotLoaded(loadedExtensionChunks);
    SaveExtensionContainer::set_loaded_chunks(std::move(loadedExtensionChunks));

    const u64 effectiveSaveId =
        group->protected_end || !belongs ? group->save_id : group->container.binding.saveId;
    load(group->world.get(), static_cast<u32>(group->world_size), file_name, effectiveSaveId,
        group->scripts.present(), group->scripts.bytes, group->last_scripts.present(), group->last_scripts.bytes);

    groups().on_after_game_load();
    XmsSaves::OnLoadFinished();

    VERIFY(graph().actor());

    Msg("* Game %s is successfully loaded from file '%s' (%.3fs)",
        requestedSaveName, file_name, timer.GetElapsed_sec());
    reportSave.loaded = true;

    return true;
}

// The save is taken at the start of the next frame: the request may come out of the middle of a script.
void CALifeStorageManager::request_save(pcstr name, bool update_name, bool show_status)
{
    SaveRequest& request = m_save_requests.emplace_back();
    request.name = name;
    request.update_name = update_name;
    request.show_status = show_status;
    activeStorageManager = this;
}
