////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_storage_manager.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator storage manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife_storage_manager.h"
#include "alife_simulator_header.h"
#include "alife_time_manager.h"
#include "alife_spawn_registry.h"
#include "alife_object_registry.h"
#include "alife_object_snapshot.h"
#include "alife_graph_registry.h"
#include "alife_group_registry.h"
#include "alife_registry_container.h"
#include "xrServer.h"
#include "Level.h"
#include "GameObject.h"
#include "saved_game_wrapper.h"
#include "save_extension_container.h"
#include "save_extension_gameplay.h"
#include "xms_game.h"
#include "save_transaction_marker.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrCore/Threading/ThreadUtil.h"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Hitches.h"
#include "MainMenu.h"
#include "ui/UISaveIndicator.h"

#include <array>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

using namespace ALife;

extern string_path g_last_saved_game;

// A save as it was taken, for the thread that writes it.
struct AsyncSaveJob
{
    std::string saveName;
    std::string finalName;
    std::string customTempName;
    // The world is what the three hold, one after another.
    std::unique_ptr<CMemoryWriter> head;
    std::unique_ptr<ALifeObjectSnapshot> objects;
    std::unique_ptr<CMemoryWriter> tail;
    std::vector<u8> customData;
    SaveExtensionContainer::ChunkSnapshot extensionBase;
    SaveExtensionGameplay::ChunkMutationList extensionMutations;
    u64 saveId{};
    bool customDataExpected{};
    bool customTempPrepared{};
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
    u32 sourceSize{};
    u32 compressedSize{};
    float captureMilliseconds{};
    float backgroundMilliseconds{};
    std::string errorStage;
    u32 errorCode{};
    bool showStatus{true};
    bool succeeded{};
};

thread_local u32 lastNativeError{};

struct AsyncSaveScratch
{
    std::unique_ptr<u8[]> compressed;
    std::unique_ptr<u8[]> validation;
    size_t compressedCapacity{};
    size_t validationCapacity{};
};

AsyncSaveScratch& async_save_scratch()
{
    thread_local AsyncSaveScratch scratch;
    return scratch;
}

void capture_native_error()
{
    lastNativeError = GetLastError();
}

bool native_file_exists(pcstr path)
{
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

bool native_clear_read_only(pcstr path)
{
    const DWORD attributes = GetFileAttributesA(path);
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_READONLY))
        return false;
    return SetFileAttributesA(path, attributes & ~FILE_ATTRIBUTE_READONLY) != FALSE;
}

bool native_remove_file(pcstr path)
{
    if (!native_file_exists(path))
        return true;
    if (DeleteFileA(path))
        return true;
    const DWORD error = GetLastError();
    if (error == ERROR_ACCESS_DENIED && native_clear_read_only(path))
    {
        if (DeleteFileA(path))
            return true;
        lastNativeError = GetLastError();
        return false;
    }
    lastNativeError = error;
    return false;
}

bool native_replace_file(pcstr source, pcstr destination)
{
    constexpr DWORD flags = MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH;
    if (MoveFileExA(source, destination, flags))
        return true;
    const DWORD error = GetLastError();
    if (error == ERROR_ACCESS_DENIED && native_clear_read_only(destination))
    {
        if (MoveFileExA(source, destination, flags))
            return true;
        lastNativeError = GetLastError();
        return false;
    }
    lastNativeError = error;
    return false;
}

bool native_flush_file(pcstr path)
{
    const HANDLE file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        capture_native_error();
        return false;
    }

    const bool flushed = FlushFileBuffers(file) != FALSE;
    if (!flushed)
        capture_native_error();
    CloseHandle(file);
    return flushed;
}

bool native_write_file_impl(pcstr path, std::span<const std::span<const u8>> parts, bool durable)
{
    const HANDLE file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        capture_native_error();
        return false;
    }

    bool succeeded = true;
    for (const std::span<const u8> part : parts)
    {
        const u8* cursor = part.data();
        size_t remaining = part.size();
        while (remaining)
        {
            const DWORD blockSize =
                static_cast<DWORD>(std::min<size_t>(remaining, std::numeric_limits<DWORD>::max()));
            DWORD written = 0;
            if (!WriteFile(file, cursor, blockSize, &written, nullptr) || written != blockSize)
            {
                capture_native_error();
                if (!lastNativeError)
                    lastNativeError = ERROR_WRITE_FAULT;
                succeeded = false;
                break;
            }
            cursor += written;
            remaining -= written;
        }
        if (!succeeded)
            break;
    }

    if (succeeded && durable && !FlushFileBuffers(file))
    {
        capture_native_error();
        succeeded = false;
    }
    CloseHandle(file);
    return succeeded;
}

bool native_write_file(pcstr path, std::span<const std::span<const u8>> parts)
{
    return native_write_file_impl(path, parts, true);
}

bool native_write_transaction_temp(pcstr path, std::span<const std::span<const u8>> parts)
{
    // Commit preflight makes every transaction temp durable before backups or the marker are touched.
    return native_write_file_impl(path, parts, false);
}

bool native_write_file(pcstr path, const void* data, size_t size)
{
    const std::array<std::span<const u8>, 1> parts{{
        {static_cast<const u8*>(data), size},
    }};
    return native_write_file(path, parts);
}

bool native_write_transaction_temp(pcstr path, const void* data, size_t size)
{
    const std::array<std::span<const u8>, 1> parts{{
        {static_cast<const u8*>(data), size},
    }};
    return native_write_transaction_temp(path, parts);
}

bool native_copy_file(pcstr source, pcstr destination)
{
    bool copied = CopyFileExA(source, destination, nullptr, nullptr, nullptr, COPY_FILE_NO_BUFFERING) != FALSE;
    DWORD copyError = copied ? ERROR_SUCCESS : GetLastError();
    if (!copied && copyError == ERROR_ACCESS_DENIED && native_clear_read_only(destination))
    {
        copied = CopyFileExA(source, destination, nullptr, nullptr, nullptr, COPY_FILE_NO_BUFFERING) != FALSE;
        copyError = copied ? ERROR_SUCCESS : GetLastError();
    }
    const bool bufferingRequired = copyError == ERROR_INVALID_FUNCTION ||
        copyError == ERROR_INVALID_PARAMETER || copyError == ERROR_NOT_SUPPORTED ||
        copyError == ERROR_CALL_NOT_IMPLEMENTED;
    if (!copied && (!bufferingRequired || !CopyFileA(source, destination, FALSE)))
    {
        lastNativeError = bufferingRequired ? GetLastError() : copyError;
        return false;
    }
    native_clear_read_only(destination);
    return native_flush_file(destination);
}

void refresh_save_index()
{
    FS.get_path("$game_saves$")->m_Flags.set(FS_Path::flNeedRescan, true);
    FS.rescan_pathes();
}

void make_companion_save_name(pcstr scopName, pcstr extensionName, string_path& companionName)
{
    xr_strcpy(companionName, scopName);
    if (char* extension = strrchr(companionName, '.'))
        xr_strcpy(extension, sizeof(companionName) - (extension - companionName), extensionName);
}

void make_custom_save_name(pcstr scopName, string_path& scocName)
{
    make_companion_save_name(scopName, ".scoc", scocName);
}

class SaveFinalLeases final
{
public:
    SaveFinalLeases() = default;
    ~SaveFinalLeases() { release(); }

    SaveFinalLeases(const SaveFinalLeases&) = delete;
    SaveFinalLeases& operator=(const SaveFinalLeases&) = delete;

    SaveFinalLeases(SaveFinalLeases&& other) noexcept { move_from(other); }

    SaveFinalLeases& operator=(SaveFinalLeases&& other) noexcept
    {
        if (this != &other)
        {
            release();
            move_from(other);
        }
        return *this;
    }

    bool acquire(const std::array<std::string, 3>& finalNames)
    {
        for (size_t index = 0; index != finalNames.size(); ++index)
        {
            handles[index] = CreateFileA(finalNames[index].c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
            if (handles[index] == INVALID_HANDLE_VALUE)
            {
                capture_native_error();
                release();
                return false;
            }
        }
        acquired = true;
        return true;
    }

    void release()
    {
        for (HANDLE& handle : handles)
        {
            if (handle != INVALID_HANDLE_VALUE)
            {
                CloseHandle(handle);
                handle = INVALID_HANDLE_VALUE;
            }
        }
        acquired = false;
    }

    [[nodiscard]] bool held() const { return acquired; }

private:
    void move_from(SaveFinalLeases& other) noexcept
    {
        handles = other.handles;
        other.handles.fill(INVALID_HANDLE_VALUE);
        acquired = other.acquired;
        other.acquired = false;
    }

private:
    std::array<HANDLE, 3> handles{INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE, INVALID_HANDLE_VALUE};
    bool acquired{};
};

struct AsyncSaveIoPreparation
{
    AsyncSaveIoPreparation() = default;
    AsyncSaveIoPreparation(const AsyncSaveIoPreparation&) = delete;
    AsyncSaveIoPreparation& operator=(const AsyncSaveIoPreparation&) = delete;
    AsyncSaveIoPreparation(AsyncSaveIoPreparation&&) noexcept = default;
    AsyncSaveIoPreparation& operator=(AsyncSaveIoPreparation&&) noexcept = default;

    [[nodiscard]] bool backups_prepared() const { return backupsPrepared && finalLeases.held(); }
    [[nodiscard]] bool custom_temp_durable() const { return customTempDurable; }
    [[nodiscard]] bool main_temp_durable() const { return mainTempDurable; }
    [[nodiscard]] const SaveExtensionContainer::FileSignature& custom_signature() const
    {
        return customSignature;
    }
    void release_final_leases() { finalLeases.release(); }

    SaveFinalLeases finalLeases;
    SaveExtensionContainer::FileSignature customSignature;
    bool backupsPrepared{};
    bool customTempDurable{};
    bool mainTempDurable{};
};

class AsyncSaveIoWorker final
{
public:
    struct Request
    {
        std::string finalName;
        std::string customTempName;
        std::span<const u8> customData;
        bool customDataExpected{};
        bool customTempPrepared{};
    };

    struct MainTempRequest
    {
        std::string tempName;
        std::array<std::span<const u8>, 2> parts;
    };

    AsyncSaveIoWorker()
    {
        worker = Threading::RunThread("Async save I/O", [this] { worker_main(); });
    }

    ~AsyncSaveIoWorker()
    {
        {
            std::unique_lock lock(mutex);
            idle.wait(lock, [this] { return !requestPending && !active; });
            stopping = true;
        }
        workAvailable.notify_one();
        worker.join();
    }

    void begin(Request&& newRequest)
    {
        {
            std::lock_guard lock(mutex);
            VERIFY(!requestPending && !mainTempPending && !active && !resultReady);
            request = std::move(newRequest);
            requestPending = true;
        }
        workAvailable.notify_one();
    }

    void publish_main_temp(MainTempRequest&& newRequest)
    {
        {
            std::lock_guard lock(mutex);
            VERIFY((requestPending || active) && !mainTempPending);
            mainTempRequest = std::move(newRequest);
            mainTempPending = true;
        }
        mainTempAvailable.notify_one();
    }

    AsyncSaveIoPreparation finish()
    {
        std::unique_lock lock(mutex);
        resultAvailable.wait(lock, [this] { return resultReady; });
        AsyncSaveIoPreparation finished = std::move(result);
        resultReady = false;
        return finished;
    }

private:
    static AsyncSaveIoPreparation prepare(const Request& request)
    {
        AsyncSaveIoPreparation prepared;
        string_path customName;
        make_custom_save_name(request.finalName.c_str(), customName);
        string_path sidecarName;
        make_companion_save_name(request.finalName.c_str(), SaveExtensionContainer::extension, sidecarName);
        const std::array<std::string, 3> finalNames{{request.finalName, customName, sidecarName}};
        if (!prepared.finalLeases.acquire(finalNames))
            return {};

        if (request.customDataExpected)
        {
            if (request.customTempPrepared)
            {
                if (!native_flush_file(request.customTempName.c_str()) ||
                    SaveExtensionContainer::read_file_signature(
                        request.customTempName.c_str(), prepared.customSignature) !=
                        SaveExtensionContainer::SignatureResult::Valid)
                {
                    return {};
                }
            }
            else if (!native_write_file(
                         request.customTempName.c_str(), request.customData.data(), request.customData.size()))
            {
                return {};
            }
            prepared.customTempDurable = true;
        }

        // Unmarked backups are recovery-inert, so early durable copies preserve crash semantics.
        for (const std::string& finalName : finalNames)
        {
            if (!native_copy_file(finalName.c_str(), (finalName + ".bak").c_str()))
                return {};
        }
        prepared.backupsPrepared = true;
        return prepared;
    }

    void worker_main()
    {
        for (;;)
        {
            Request current;
            {
                std::unique_lock lock(mutex);
                workAvailable.wait(lock, [this] { return stopping || requestPending; });
                if (stopping && !requestPending)
                    return;
                current = std::move(request);
                requestPending = false;
                active = true;
            }

            AsyncSaveIoPreparation completed = prepare(current);
            MainTempRequest currentMainTemp;
            {
                std::unique_lock lock(mutex);
                mainTempAvailable.wait(lock, [this] { return mainTempPending; });
                currentMainTemp = std::move(mainTempRequest);
                mainTempPending = false;
            }
            if (completed.backups_prepared())
            {
                if (native_write_file(currentMainTemp.tempName.c_str(), currentMainTemp.parts))
                    completed.mainTempDurable = true;
                else
                    completed = AsyncSaveIoPreparation{};
            }
            {
                std::lock_guard lock(mutex);
                result = std::move(completed);
                active = false;
                resultReady = true;
            }
            resultAvailable.notify_one();
            idle.notify_all();
        }
    }

private:
    std::mutex mutex;
    std::condition_variable workAvailable;
    std::condition_variable mainTempAvailable;
    std::condition_variable resultAvailable;
    std::condition_variable idle;
    Request request;
    MainTempRequest mainTempRequest;
    AsyncSaveIoPreparation result;
    bool requestPending{};
    bool mainTempPending{};
    bool resultReady{};
    bool active{};
    bool stopping{};
    std::thread worker;
};

bool commit_save_set(
    pcstr scopName, pcstr scopTemp, pcstr scocTemp, pcstr sidecarTemp, bool customDataExpected, u64 saveId,
    AsyncSaveIoPreparation& ioPreparation)
{
    string_path scocName;
    make_custom_save_name(scopName, scocName);
    string_path sidecarName;
    make_companion_save_name(scopName, SaveExtensionContainer::extension, sidecarName);
    const std::string transactionMarker = std::string(scopName) + SaveTransactionMarker::suffix;

    bool backupsPrepared = ioPreparation.backups_prepared();
    if (backupsPrepared)
    {
        SaveTransactionMarker::State markerState;
        if (SaveTransactionMarker::read(transactionMarker.c_str(), markerState) !=
            SaveTransactionMarker::ReadResult::Missing)
        {
            ioPreparation.release_final_leases();
            backupsPrepared = false;
        }
    }
    if (!backupsPrepared && !CSavedGameWrapper::recover_interrupted_save_file_for_commit(scopName))
        return false;

    struct TransactionFile
    {
        std::string finalName;
        std::string tempName;
        std::string backupName;
        bool install{};
        bool tempDurable{};
        bool hadFinal{};
    };

    std::array<TransactionFile, 3> files{{
        {scopName, scopTemp, std::string(scopName) + ".bak", true,
            ioPreparation.main_temp_durable()},
        {scocName, scocTemp, std::string(scocName) + ".bak", customDataExpected,
            ioPreparation.custom_temp_durable()},
        {sidecarName, sidecarTemp, std::string(sidecarName) + ".bak", true, false},
    }};

    for (TransactionFile& file : files)
    {
        if (file.install && (!native_file_exists(file.tempName.c_str()) ||
                (!file.tempDurable && !native_flush_file(file.tempName.c_str()))))
            return false;
        file.hadFinal = backupsPrepared || native_file_exists(file.finalName.c_str());
        if (!file.hadFinal && !native_remove_file(file.backupName.c_str()))
            return false;
    }

    const auto restore_previous = [&files]()
    {
        constexpr std::array<size_t, 2> companionOrder{1, 2};
        for (const size_t index : companionOrder)
        {
            TransactionFile& file = files[index];
            bool restored = false;
            if (file.hadFinal)
                restored = native_copy_file(file.backupName.c_str(), file.finalName.c_str());
            else
                restored = native_remove_file(file.finalName.c_str());
            if (!restored)
                return false;
        }

        TransactionFile& main = files[0];
        return main.hadFinal ? native_copy_file(main.backupName.c_str(), main.finalName.c_str()) :
                               native_remove_file(main.finalName.c_str());
    };

    if (!backupsPrepared)
    {
        // Backups are copied before the main commit marker is removed, so a crash never exposes a partial backup set.
        for (TransactionFile& file : files)
        {
            if (!file.hadFinal)
                continue;
            if (!native_copy_file(file.finalName.c_str(), file.backupName.c_str()))
                return false;
        }
    }

    xr_vector<u8> markerContents;
    SaveTransactionMarker::State markerState;
    markerState.saveId = saveId;
    markerState.flags = customDataExpected ? SaveTransactionMarker::customDataExpected : 0;
    if (files[0].hadFinal)
        markerState.flags |= SaveTransactionMarker::previousMainPresent;
    if (files[1].hadFinal)
        markerState.flags |= SaveTransactionMarker::previousCustomPresent;
    if (files[2].hadFinal)
        markerState.flags |= SaveTransactionMarker::previousSidecarPresent;
    SaveTransactionMarker::build(markerState, markerContents);
    if (!native_write_file(transactionMarker.c_str(), markerContents.data(), markerContents.size()))
    {
        const u32 markerWriteError = lastNativeError;
        if (!native_remove_file(transactionMarker.c_str()))
            Msg("! Incomplete save transaction marker could not be removed for '%s'", scopName);
        lastNativeError = markerWriteError;
        return false;
    }
    ioPreparation.release_final_leases();

    if (!native_remove_file(files[0].finalName.c_str()))
    {
        native_remove_file(transactionMarker.c_str());
        return false;
    }

    constexpr std::array<size_t, 2> companionOrder{1, 2};
    for (const size_t index : companionOrder)
    {
        TransactionFile& file = files[index];
        const bool updated = file.install ?
            native_replace_file(file.tempName.c_str(), file.finalName.c_str()) :
            native_remove_file(file.finalName.c_str());
        if (!updated)
        {
            if (restore_previous())
                native_remove_file(transactionMarker.c_str());
            return false;
        }
    }

    if (!native_replace_file(files[0].tempName.c_str(), files[0].finalName.c_str()))
    {
        if (restore_previous())
            native_remove_file(transactionMarker.c_str());
        return false;
    }
    if (!native_remove_file(transactionMarker.c_str()))
        Msg("! Saved game transaction marker could not be removed for '%s'", scopName);
    return true;
}

AsyncSaveCompletion execute_save_job(AsyncSaveJob&& job, AsyncSaveIoWorker& ioWorker)
{
    lastNativeError = 0;
    CTimer timer;
    timer.Start();

    AsyncSaveCompletion completion;
    completion.saveName = job.saveName;
    completion.finalName = job.finalName;
    completion.showStatus = job.showStatus;
    completion.captureMilliseconds = job.captureMilliseconds;

    CMemoryWriter source;
    source.reserve(job.head->tell() + job.objects->size() + job.tail->tell());
    source.w(job.head->pointer(), job.head->tell());
    job.objects->write(source);
    source.w(job.tail->pointer(), job.tail->tell());
    job.objects.reset();
    const u8* sourceData = source.pointer();
    const size_t sourceSize = source.tell();

    if (sourceSize > std::numeric_limits<u32>::max() || sourceSize > CSavedGameWrapper::maxSourceSize)
    {
        completion.errorCode = ERROR_FILE_TOO_LARGE;
        completion.errorStage = "validate save source size";
        if (job.customDataExpected)
            native_remove_file(job.customTempName.c_str());
        completion.backgroundMilliseconds = timer.GetElapsed_sec() * 1000.f;
        return completion;
    }
    completion.sourceSize = static_cast<u32>(sourceSize);

    const std::string transactionMarker = job.finalName + SaveTransactionMarker::suffix;
    SaveTransactionMarker::State markerState;
    const bool ioPreparationStarted =
        SaveTransactionMarker::read(transactionMarker.c_str(), markerState) ==
        SaveTransactionMarker::ReadResult::Missing;
    if (ioPreparationStarted)
    {
        ioWorker.begin({job.finalName, job.customTempName, job.customData,
            job.customDataExpected, job.customTempPrepared});
    }

    AsyncSaveScratch& scratch = async_save_scratch();
    const size_t compressionCapacity = rtc_csize(completion.sourceSize);
    if (scratch.compressedCapacity < compressionCapacity)
    {
        scratch.compressed = std::make_unique_for_overwrite<u8[]>(compressionCapacity);
        scratch.compressedCapacity = compressionCapacity;
    }
    completion.compressedSize = static_cast<u32>(rtc_compress(
        scratch.compressed.get(), scratch.compressedCapacity, sourceData, sourceSize));

    const u32 marker = u32(-1);
    const u32 version = ALIFE_VERSION;
    const std::array<u32, 3> saveHeader{marker, version, completion.sourceSize};
    const std::array<std::span<const u8>, 2> saveParts{{
        {reinterpret_cast<const u8*>(saveHeader.data()), sizeof(saveHeader)},
        {scratch.compressed.get(), completion.compressedSize},
    }};

    string_path saveIdText;
    xr_sprintf(saveIdText, "%016llx", static_cast<unsigned long long>(job.saveId));
    const std::string scopTemp = job.finalName + "." + saveIdText + ".tmp";
    string_path sidecarName;
    make_companion_save_name(job.finalName.c_str(), SaveExtensionContainer::extension, sidecarName);
    const std::string sidecarTemp = std::string(sidecarName) + "." + saveIdText + ".tmp";
    if (ioPreparationStarted)
        ioWorker.publish_main_temp({scopTemp, saveParts});

    if (scratch.validationCapacity < sourceSize)
    {
        scratch.validation = std::make_unique_for_overwrite<u8[]>(sourceSize);
        scratch.validationCapacity = sourceSize;
    }
    // The decompressor treats this length as the exact expected output size, not merely buffer capacity.
    const size_t decodedSize = rtc_decompress(
        scratch.validation.get(), sourceSize, scratch.compressed.get(), completion.compressedSize);
    bool written = decodedSize == sourceSize &&
        memcmp(scratch.validation.get(), sourceData, sourceSize) == 0;
    if (!written)
        completion.errorStage = "compression validation";

    SaveExtensionContainer::Binding binding;
    if (written)
    {
        binding.saveId = job.saveId;
        binding.sourceSize = completion.sourceSize;
        binding.compressedSize = completion.compressedSize;
        binding.scop.size = sizeof(saveHeader) + completion.compressedSize;
        binding.scop.checksum = crc32(saveHeader.data(), sizeof(saveHeader));
        binding.scop.checksum =
            crc32(scratch.compressed.get(), completion.compressedSize, binding.scop.checksum);
        binding.scop.present = true;
    }
    if (written && job.customDataExpected && !job.customTempPrepared)
    {
        binding.scoc = SaveExtensionContainer::make_signature({job.customData.data(), job.customData.size()});
    }

    SaveExtensionContainer::ChunkList extensionChunks;
    if (written && job.extensionBase)
        extensionChunks = *job.extensionBase;
    if (written && !SaveExtensionGameplay::apply_mutations(
            extensionChunks, std::move(job.extensionMutations)))
    {
        written = false;
        completion.errorStage = "merge save extensions";
    }

    AsyncSaveIoPreparation ioPreparation;
    if (ioPreparationStarted)
        ioPreparation = ioWorker.finish();
    if (written && job.customDataExpected && job.customTempPrepared)
    {
        const bool signedCustom = ioPreparation.custom_temp_durable() ?
            (binding.scoc = ioPreparation.custom_signature()).present :
            native_flush_file(job.customTempName.c_str()) &&
                SaveExtensionContainer::read_file_signature(
                    job.customTempName.c_str(), binding.scoc) == SaveExtensionContainer::SignatureResult::Valid;
        if (!signedCustom)
        {
            written = false;
            completion.errorStage = "sign script save data";
        }
    }

    xr_vector<u8> sidecar;
    if (written && !SaveExtensionContainer::build(binding, extensionChunks, sidecar))
    {
        written = false;
        completion.errorStage = "encode save extensions";
    }
    if (written && !ioPreparation.main_temp_durable() &&
        !native_write_transaction_temp(scopTemp.c_str(), saveParts))
    {
        written = false;
        completion.errorStage = "write save data";
    }
    if (written && job.customDataExpected && !job.customTempPrepared &&
        !ioPreparation.custom_temp_durable() && !native_write_transaction_temp(
            job.customTempName.c_str(), job.customData.data(), job.customData.size()))
    {
        written = false;
        completion.errorStage = "write script save data";
    }
    if (written && !native_write_transaction_temp(sidecarTemp.c_str(), sidecar.data(), sidecar.size()))
    {
        written = false;
        completion.errorStage = "write save extensions";
    }
    if (written && !commit_save_set(job.finalName.c_str(), scopTemp.c_str(), job.customTempName.c_str(),
            sidecarTemp.c_str(), job.customDataExpected, job.saveId, ioPreparation))
    {
        written = false;
        completion.errorStage = "commit save files";
    }
    if (!written)
    {
        completion.errorCode = lastNativeError;
        native_remove_file(scopTemp.c_str());
        if (job.customDataExpected)
            native_remove_file(job.customTempName.c_str());
        native_remove_file(sidecarTemp.c_str());
        completion.backgroundMilliseconds = timer.GetElapsed_sec() * 1000.f;
        return completion;
    }

    completion.backgroundMilliseconds = timer.GetElapsed_sec() * 1000.f;
    completion.succeeded = true;
    return completion;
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

            AsyncSaveCompletion completion = execute_save_job(std::move(job), ioWorker);

            {
                std::lock_guard lock(mutex);
                completions.emplace_back(std::move(completion));
                active = false;
            }
            idle.notify_all();
        }
    }

private:
    AsyncSaveIoWorker ioWorker;
    std::mutex mutex;
    std::condition_variable workAvailable;
    std::condition_variable idle;
    std::deque<AsyncSaveJob> jobs;
    std::deque<AsyncSaveCompletion> completions;
    bool active{};
    bool stopping{};
    std::thread worker;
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

    string_path customName;
    make_custom_save_name(job.finalName.c_str(), customName);
    string_path customPreserved;
    strconcat(sizeof(customPreserved), customPreserved, customName, ".", saveIdText, ".preserved");
    const bool hadCustomData = native_file_exists(customName);
    const std::string markerName = job.finalName + SaveTransactionMarker::suffix;
    SaveTransactionMarker::State marker;
    marker.saveId = job.saveId;
    marker.flags = SaveTransactionMarker::legacyCustomCapture;
    if (native_file_exists(job.finalName.c_str()))
        marker.flags |= SaveTransactionMarker::previousMainPresent;
    if (hadCustomData)
        marker.flags |= SaveTransactionMarker::previousCustomPresent;
    xr_vector<u8> markerContents;
    SaveTransactionMarker::build(marker, markerContents);
    if (!native_write_file(markerName.c_str(), markerContents.data(), markerContents.size()) ||
        (hadCustomData && !native_copy_file(customName, customPreserved)))
    {
        if (hadCustomData && native_file_exists(customPreserved))
            native_replace_file(customPreserved, customName);
        native_remove_file(markerName.c_str());
        return false;
    }

    luabind::functor<void> beforeSave;
    if (GEnv.ScriptEngine->functor("alife_storage_manager.CALifeStorageManager_before_save", beforeSave))
        beforeSave(job.saveName.c_str(), saveIdText);

    string_path legacyTempName;
    strconcat(sizeof(legacyTempName), legacyTempName, customName, ".tmp");
    bool ready = true;
    if (native_file_exists(job.customTempName.c_str()))
        job.customDataExpected = true;
    else if (native_file_exists(legacyTempName))
    {
        job.customDataExpected = true;
        ready = native_replace_file(legacyTempName, job.customTempName.c_str());
    }
    else if (native_file_exists(customName))
    {
        job.customDataExpected = true;
        ready = native_copy_file(customName, job.customTempName.c_str());
    }

    const bool customRestored =
        hadCustomData ? native_replace_file(customPreserved, customName) : native_remove_file(customName);
    ready = customRestored && native_remove_file(markerName.c_str()) && ready;
    if (!ready || !job.customDataExpected)
        return ready;

    SaveExtensionContainer::FileSignature signature;
    job.customTempPrepared = SaveExtensionContainer::read_file_signature(job.customTempName.c_str(), signature) ==
        SaveExtensionContainer::SignatureResult::Valid;
    return job.customTempPrepared;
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
    bool allSucceeded = !activeStorageManager || activeStorageManager->take_requested_save();

    auto completions = async_save_coordinator().take_completions();
    if (completions.empty())
        return allSucceeded;

    refresh_save_index();
    for (const auto& completion : completions)
    {
        if (!completion.succeeded)
        {
            allSucceeded = false;
            Msg("! Asynchronous save transaction failed for '%s' during %s (system error %u); "
                "the previous save set was preserved", completion.saveName.c_str(),
                completion.errorStage.empty() ? "unknown stage" : completion.errorStage.c_str(), completion.errorCode);
            if (completion.showStatus)
                show_save_status(false);
            continue;
        }

        Msg("* Game %s is successfully saved to file '%s' (capture %.3f ms, background %.3f ms)",
            completion.saveName.c_str(), completion.finalName.c_str(),
            completion.captureMilliseconds, completion.backgroundMilliseconds);
        CrashReporter::SetSavePath(completion.finalName.c_str());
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
    const SaveRequest request = std::move(m_save_requests.front());
    m_save_requests.pop_front();
    {
        // What the level's objects know of themselves reaches their server objects first. (Their states go once a second
        // otherwise: a box of rounds would be saved as full as it was before the magazine was filled from it.)
        const Hitches::Scope work(Hitches::Work::Save, "the objects of the level");
        Level().StatesToServer();
        Level().ClientSave();
    }
    return take_save(request.name.c_str(), request.update_name, request.show_status);
}

bool CALifeStorageManager::save(LPCSTR save_name, bool update_name, bool show_status)
{
    if (saveCaptureScopeActive)
    {
        Msg("! Reentrant save capture request was rejected");
        return false;
    }
    const SaveCaptureScope captureScope;
    return take_save(save_name, update_name, show_status);
}

bool CALifeStorageManager::take_save(LPCSTR save_name_no_check, bool update_name, bool show_status)
{
    const DiagnosticOperation operation("save_game");
    pcstr gameSaveExtension = SAVE_EXTENSION;

    LPCSTR game_saves_path = FS.get_path("$game_saves$")->m_Path;

    std::error_code directoryError;
    const std::filesystem::path saveDirectory(game_saves_path);
    if ((!std::filesystem::exists(saveDirectory, directoryError) &&
            !std::filesystem::create_directories(saveDirectory, directoryError)) ||
        directoryError || !std::filesystem::is_directory(saveDirectory, directoryError))
    {
        const u32 errorCode = directoryError ? directoryError.value() : ERROR_DIRECTORY;
        Msg("! Cannot prepare the save directory (system error %u)", errorCode);
        if (show_status)
            show_save_status(false);
        return false;
    }

    string_path save_name;
    strncpy_s(save_name, sizeof(save_name), save_name_no_check ? save_name_no_check : "",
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
    const bool taken = capture_world(job);
    if (!update_name || !taken)
        xr_strcpy(m_save_name, saveBackup);
    if (!taken)
    {
        native_remove_file(job.customTempName.c_str());
        if (show_status)
            show_save_status(false);
        return false;
    }
    async_save_coordinator().enqueue(std::move(job));
    activeStorageManager = this;
    return true;
}

// Everything of a save, as it is at this moment: no frame passes and no script runs between two parts of it but the ones
// that are asked for theirs.
bool CALifeStorageManager::capture_world(AsyncSaveJob& job)
{
    const Hitches::Scope work(Hitches::Work::Save, job.saveName.c_str());
    CTimer timer;
    timer.Start();
    float previous = 0.f;
    const auto stage = [&] {
        const float now = timer.GetElapsed_sec() * 1000.f;
        return now - std::exchange(previous, now);
    };

    job.saveId = static_cast<u64>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    string32 saveIdText;
    xr_sprintf(saveIdText, "%016llx", static_cast<unsigned long long>(job.saveId));
    string_path finalName;
    FS.update_path(finalName, "$game_saves$", job.saveName.c_str());
    string_path customName;
    make_custom_save_name(finalName, customName);
    job.finalName = finalName;
    job.customTempName = std::string(customName) + "." + saveIdText + ".tmp";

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
    Msg("* Game %s is taken in %.1f ms: scripts %.1f ms, quests of modules %.1f ms, %u objects %.1f ms (%u by scripts and "
        "modules), the rest %.1f ms",
        job.saveName.c_str(), previous, scripts, quests, job.objects->count(), world, job.objects->scripted(), rest);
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
    if (!save_name || !save_name[0])
        return false;

    string_path mainName;
    CSavedGameWrapper::saved_game_full_name(save_name, mainName, SAVE_EXTENSION);
    if (!FS.exist(mainName))
    {
        CSavedGameWrapper::saved_game_full_name(save_name, mainName, SAVE_EXTENSION_LEGACY);
        if (!FS.exist(mainName))
            return false;
    }

    SaveExtensionContainer::FileSignature scopSignature;
    if (SaveExtensionContainer::read_file_signature(mainName, scopSignature) !=
        SaveExtensionContainer::SignatureResult::Valid)
    {
        Msg("! Cannot read saved game '%s'", mainName);
        return false;
    }

    string_path customName;
    make_custom_save_name(mainName, customName);
    SaveExtensionContainer::FileSignature scocSignature;
    if (SaveExtensionContainer::read_file_signature(customName, scocSignature) ==
        SaveExtensionContainer::SignatureResult::Error)
    {
        Msg("! Cannot read custom save companion '%s'", customName);
        return false;
    }

    string_path sidecarName;
    make_companion_save_name(mainName, SaveExtensionContainer::extension, sidecarName);
    SaveExtensionContainer::Container extensions;
    const auto extensionResult =
        SaveExtensionContainer::load(sidecarName, scopSignature, scocSignature, extensions);
    if (extensionResult == SaveExtensionContainer::LoadResult::IoError ||
        extensionResult == SaveExtensionContainer::LoadResult::Invalid)
    {
        Msg("! Cannot load save extensions '%s'", sidecarName);
        return false;
    }
    return true;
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
    if (!CSavedGameWrapper::recover_interrupted_save(save_name_no_check))
    {
        Msg("! Cannot recover the interrupted save transaction for '%s'", save_name_no_check);
        return false;
    }

    pcstr gameSaveExtension = SAVE_EXTENSION;

    LPCSTR game_saves_path = FS.get_path("$game_saves$")->m_Path;

    string_path save_name;
    strncpy_s(save_name, sizeof(save_name), save_name_no_check ? save_name_no_check : "",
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
        xr_strcpy(requestedSaveName, std::filesystem::path(m_save_name).stem().string().c_str());

    string_path file_name;
    FS.update_path(file_name, "$game_saves$", m_save_name);
    if (!FS.exist(file_name) && CSavedGameWrapper::valid_saved_game(requestedSaveName))
    {
        CSavedGameWrapper::saved_game_full_name(requestedSaveName, file_name, SAVE_EXTENSION);
        if (!FS.exist(file_name))
            CSavedGameWrapper::saved_game_full_name(requestedSaveName, file_name, SAVE_EXTENSION_LEGACY);
    }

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

    constexpr pcstr mismatch = "Saved game version mismatch or saved game is corrupted";
    CSavedGameWrapper::PreparedSource preparedSource;
    CSavedGameWrapper::SaveMetadata metadata;
    SaveExtensionContainer::FileSignature scopSignature;
    u64 preparedScopSize = 0;
    u32 preparedScopChecksum = 0;
    const CSavedGameWrapper::PreparedLoadResult preparedResult = CSavedGameWrapper::consume_prepared_load(
        requestedSaveName, preparedSource, metadata, preparedScopSize, preparedScopChecksum);
    if (preparedResult != CSavedGameWrapper::PreparedLoadResult::Ready)
    {
        if (preparedResult == CSavedGameWrapper::PreparedLoadResult::Invalid)
            Msg("! %s [%s]", mismatch, file_name);
        else
            Msg("! Cannot acquire an immutable saved game snapshot [%s]", file_name);
        xr_strcpy(m_save_name, saveBackup);
        return false;
    }

    xr_strcpy(file_name, preparedSource.path);
    const std::string canonicalFileName = std::filesystem::path(file_name).filename().string();
    const std::string activeSaveExtension = std::filesystem::path(file_name).extension().string();
    xr_strcpy(m_save_name, canonicalFileName.c_str());
    CrashReporter::SetSavePath(file_name);

    string512 temp;
    strconcat(temp, StringTable().translate("st_loading_saved_game").c_str(),
        " \"", requestedSaveName, activeSaveExtension.c_str(), "\"");

    g_pGamePersistent->LoadTitle(temp);

    const u32 source_count = static_cast<u32>(metadata.sourceSize);

    void* source_data = const_cast<u8*>(preparedSource.data);
    scopSignature = {preparedScopSize, preparedScopChecksum, true};

    const auto companionContents = [](const CSavedGameWrapper::PreparedCompanion& companion)
    {
        return std::span<const u8>(companion.data, companion.size);
    };

    SaveExtensionContainer::ChunkList loadedExtensionChunks;
    SaveExtensionContainer::FileSignature scocSignature;
    string_path customName;
    make_custom_save_name(file_name, customName);
    if (preparedSource.custom.present)
        scocSignature = SaveExtensionContainer::make_signature(companionContents(preparedSource.custom));

    string_path sidecarName;
    make_companion_save_name(file_name, SaveExtensionContainer::extension, sidecarName);
    SaveExtensionContainer::Container extensions;
    const auto extensionResult = preparedSource.extensions.present ?
        SaveExtensionContainer::load(
            companionContents(preparedSource.extensions), scopSignature, scocSignature, extensions) :
        SaveExtensionContainer::LoadResult::Missing;
    if (extensionResult == SaveExtensionContainer::LoadResult::Invalid)
    {
        Msg("! Cannot load save extensions '%s'", sidecarName);
        xr_strcpy(m_save_name, saveBackup);
        return false;
    }
    if (extensionResult == SaveExtensionContainer::LoadResult::Valid)
    {
        if (extensions.skippedChunks)
            Msg("! Ignored %u corrupted save-extension chunks in '%s'", extensions.skippedChunks, sidecarName);
        loadedExtensionChunks = std::move(extensions.chunks);
    }
    else if (extensionResult == SaveExtensionContainer::LoadResult::SignatureMismatch)
    {
        Msg("! Ignored stale save extensions in '%s'", sidecarName);
    }
    // XMS: what a module brought stays with the lineage the .scop carries, whatever game saved it last
    XmsSaves::ResolveLineage(std::span<const u8>(preparedSource.data, source_count), sidecarName,
        preparedSource.extensions.present ? companionContents(preparedSource.extensions) : std::span<const u8>(),
        extensionResult == SaveExtensionContainer::LoadResult::Valid, extensions.binding.saveId, loadedExtensionChunks);

    unload();
    reload(m_section);

    SaveExtensionGameplay::stage_chunks(loadedExtensionChunks);
    // XMS: module manifest diff + per-module blob snapshot
    XmsGame::OnSnapshotLoaded(loadedExtensionChunks);
    SaveExtensionContainer::set_loaded_chunks(std::move(loadedExtensionChunks));

    const u64 effectiveSaveId = metadata.protectedFormat ||
            extensionResult != SaveExtensionContainer::LoadResult::Valid ?
        metadata.saveId : extensions.binding.saveId;
    load(source_data, source_count, file_name, effectiveSaveId,
        preparedSource.custom.present, companionContents(preparedSource.custom),
        preparedSource.customBackup.present, companionContents(preparedSource.customBackup));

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
