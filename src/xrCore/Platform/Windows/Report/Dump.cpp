// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "Report.h"

#include <dbghelp.h>

#include <cstddef>

namespace Report
{
namespace
{
BOOL CALLBACK minidump_callback(
    PVOID, const PMINIDUMP_CALLBACK_INPUT input, PMINIDUMP_CALLBACK_OUTPUT output)
{
    if (!input || !output)
        return FALSE;

    switch (input->CallbackType)
    {
    case ThreadCallback:
    case ThreadExCallback:
        output->ThreadWriteFlags &= ~ThreadWriteStack;
        return TRUE;
    case ModuleCallback:
        output->ModuleWriteFlags &= ~(ModuleWriteDataSeg | ModuleWriteTlsData | ModuleWriteCodeSegs);
        return TRUE;
    case MemoryCallback:
        return FALSE;
    case CancelCallback:
        output->Cancel = FALSE;
        output->CheckCancel = FALSE;
        return TRUE;
    default:
        return TRUE;
    }
}

template <typename Type>
Type* rva_pointer(std::byte* base, size_t size, RVA rva, size_t count = 1)
{
    const size_t offset = rva;
    if (offset > size || count > (size - offset) / sizeof(Type))
        return nullptr;
    return reinterpret_cast<Type*>(base + offset);
}

void redact_minidump_string(std::byte* base, size_t size, RVA rva)
{
    auto* text = rva_pointer<MINIDUMP_STRING>(base, size, rva);
    if (!text || text->Length % sizeof(wchar_t) || rva > size - offsetof(MINIDUMP_STRING, Buffer))
        return;

    const size_t characters = text->Length / sizeof(wchar_t);
    const size_t availableCharacters =
        (size - rva - offsetof(MINIDUMP_STRING, Buffer)) / sizeof(wchar_t);
    if (characters + 1 > availableCharacters)
        return;

    wchar_t* buffer = text->Buffer;
    size_t nameStart = 0;
    for (size_t index = 0; index != characters; ++index)
    {
        if (buffer[index] == L'\\' || buffer[index] == L'/')
            nameStart = index + 1;
    }

    const size_t nameLength = characters - nameStart;
    if (nameStart)
        memmove(buffer, buffer + nameStart, nameLength * sizeof(wchar_t));
    memset(buffer + nameLength, 0, (characters - nameLength + 1) * sizeof(wchar_t));
    text->Length = static_cast<ULONG32>(nameLength * sizeof(wchar_t));
}

void redact_minidump_ascii_path(
    std::byte* base, size_t size, const MINIDUMP_LOCATION_DESCRIPTOR& location, size_t textOffset)
{
    if (!location.Rva || location.Rva > size || location.DataSize > size - location.Rva ||
        textOffset >= location.DataSize)
    {
        return;
    }

    char* text = reinterpret_cast<char*>(base + location.Rva + textOffset);
    const size_t capacity = location.DataSize - textOffset;
    const size_t length = strnlen_s(text, capacity);
    if (length == capacity)
        return;

    size_t nameStart = 0;
    for (size_t index = 0; index != length; ++index)
    {
        if (text[index] == '\\' || text[index] == '/')
            nameStart = index + 1;
    }
    if (!nameStart)
        return;

    const size_t nameLength = length - nameStart;
    memmove(text, text + nameStart, nameLength);
    memset(text + nameLength, 0, capacity - nameLength);
}

void redact_minidump_module_debug_paths(std::byte* base, size_t size, const MINIDUMP_MODULE& module)
{
    constexpr u32 RsdsSignature = 0x53445352;
    constexpr u32 Nb10Signature = 0x3031424e;
    if (module.CvRecord.DataSize >= sizeof(u32) && module.CvRecord.Rva <= size - sizeof(u32))
    {
        u32 signature = 0;
        memcpy(&signature, base + module.CvRecord.Rva, sizeof(signature));
        if (signature == RsdsSignature)
            redact_minidump_ascii_path(base, size, module.CvRecord, 24);
        else if (signature == Nb10Signature)
            redact_minidump_ascii_path(base, size, module.CvRecord, 16);
    }

    auto* misc = rva_pointer<IMAGE_DEBUG_MISC>(base, size, module.MiscRecord.Rva);
    if (!misc || module.MiscRecord.DataSize < offsetof(IMAGE_DEBUG_MISC, Data) ||
        misc->Length > module.MiscRecord.DataSize || misc->Unicode)
    {
        return;
    }
    redact_minidump_ascii_path(base, size, module.MiscRecord, offsetof(IMAGE_DEBUG_MISC, Data));
}

bool erase_minidump_location(
    std::byte* base, size_t size, MINIDUMP_LOCATION_DESCRIPTOR& location)
{
    if (!location.DataSize)
    {
        location.Rva = 0;
        return true;
    }
    if (!location.Rva || location.Rva > size || location.DataSize > size - location.Rva)
        return false;

    memset(base + location.Rva, 0, location.DataSize);
    location = {};
    return true;
}

template <typename ThreadList, typename Thread>
bool erase_minidump_thread_stacks(
    std::byte* base, size_t size, const MINIDUMP_DIRECTORY& directory)
{
    auto* list = rva_pointer<ThreadList>(base, size, directory.Location.Rva);
    if (!list || directory.Location.Rva > size ||
        directory.Location.DataSize < offsetof(ThreadList, Threads))
    {
        return false;
    }

    const size_t availableEntries =
        (directory.Location.DataSize - offsetof(ThreadList, Threads)) / sizeof(Thread);
    if (list->NumberOfThreads > availableEntries)
        return false;

    for (ULONG32 index = 0; index != list->NumberOfThreads; ++index)
    {
        Thread& thread = list->Threads[index];
        if (!erase_minidump_location(base, size, thread.Stack.Memory))
            return false;
        thread.Stack.StartOfMemoryRange = 0;
    }
    return true;
}

bool erase_minidump_memory_list(
    std::byte* base, size_t size, const MINIDUMP_DIRECTORY& directory)
{
    auto* list = rva_pointer<MINIDUMP_MEMORY_LIST>(base, size, directory.Location.Rva);
    if (!list || directory.Location.Rva > size ||
        directory.Location.DataSize < offsetof(MINIDUMP_MEMORY_LIST, MemoryRanges))
    {
        return false;
    }

    const size_t availableEntries =
        (directory.Location.DataSize - offsetof(MINIDUMP_MEMORY_LIST, MemoryRanges)) /
        sizeof(MINIDUMP_MEMORY_DESCRIPTOR);
    if (list->NumberOfMemoryRanges > availableEntries)
        return false;

    for (ULONG32 index = 0; index != list->NumberOfMemoryRanges; ++index)
    {
        MINIDUMP_MEMORY_DESCRIPTOR& range = list->MemoryRanges[index];
        if (!erase_minidump_location(base, size, range.Memory))
            return false;
        range.StartOfMemoryRange = 0;
    }
    list->NumberOfMemoryRanges = 0;
    return true;
}

bool erase_minidump_memory64_list(
    std::byte* base, size_t size, const MINIDUMP_DIRECTORY& directory)
{
    auto* list = rva_pointer<MINIDUMP_MEMORY64_LIST>(base, size, directory.Location.Rva);
    if (!list || directory.Location.Rva > size ||
        directory.Location.DataSize < offsetof(MINIDUMP_MEMORY64_LIST, MemoryRanges))
    {
        return false;
    }

    const size_t availableEntries =
        (directory.Location.DataSize - offsetof(MINIDUMP_MEMORY64_LIST, MemoryRanges)) /
        sizeof(MINIDUMP_MEMORY_DESCRIPTOR64);
    if (list->NumberOfMemoryRanges > availableEntries || list->BaseRva > size)
        return false;

    u64 payloadRva = list->BaseRva;
    for (ULONG64 index = 0; index != list->NumberOfMemoryRanges; ++index)
    {
        MINIDUMP_MEMORY_DESCRIPTOR64& range = list->MemoryRanges[index];
        if (range.DataSize > size - payloadRva)
            return false;
        memset(base + static_cast<size_t>(payloadRva), 0, static_cast<size_t>(range.DataSize));
        payloadRva += range.DataSize;
        range = {};
    }
    list->NumberOfMemoryRanges = 0;
    list->BaseRva = 0;
    return true;
}

// What the system wrote against the wishes of the callback, and the folders in the names of the modules.
bool sanitize_minidump(const HANDLE file)
{
    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(file, &fileSize) || fileSize.QuadPart <= 0)
        return false;

    const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, 0, nullptr);
    if (!mapping)
        return false;

    auto* base = static_cast<std::byte*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0));
    CloseHandle(mapping);
    if (!base)
        return false;

    const size_t size = static_cast<size_t>(fileSize.QuadPart);
    auto* header = rva_pointer<MINIDUMP_HEADER>(base, size, 0);
    bool valid = header && header->Signature == MINIDUMP_SIGNATURE;
    if (valid)
    {
        auto* directories =
            rva_pointer<MINIDUMP_DIRECTORY>(base, size, header->StreamDirectoryRva, header->NumberOfStreams);
        valid = !!directories;
        for (ULONG32 index = 0; valid && index != header->NumberOfStreams; ++index)
        {
            const MINIDUMP_DIRECTORY& directory = directories[index];
            if (directory.StreamType == ThreadListStream)
            {
                valid = erase_minidump_thread_stacks<MINIDUMP_THREAD_LIST, MINIDUMP_THREAD>(
                    base, size, directory);
            }
            else if (directory.StreamType == ThreadExListStream)
            {
                valid = erase_minidump_thread_stacks<MINIDUMP_THREAD_EX_LIST, MINIDUMP_THREAD_EX>(
                    base, size, directory);
            }
            else if (directory.StreamType == ModuleListStream)
            {
                auto* list = rva_pointer<MINIDUMP_MODULE_LIST>(base, size, directory.Location.Rva);
                if (!list || directory.Location.Rva > size)
                    continue;
                const size_t moduleBytes = offsetof(MINIDUMP_MODULE_LIST, Modules) +
                    static_cast<size_t>(list->NumberOfModules) * sizeof(MINIDUMP_MODULE);
                if (moduleBytes > size - directory.Location.Rva)
                    continue;
                for (ULONG32 module = 0; module != list->NumberOfModules; ++module)
                {
                    redact_minidump_string(base, size, list->Modules[module].ModuleNameRva);
                    redact_minidump_module_debug_paths(base, size, list->Modules[module]);
                }
            }
            else if (directory.StreamType == UnloadedModuleListStream)
            {
                auto* list = rva_pointer<MINIDUMP_UNLOADED_MODULE_LIST>(base, size, directory.Location.Rva);
                if (!list || list->SizeOfEntry < sizeof(MINIDUMP_UNLOADED_MODULE) ||
                    directory.Location.Rva > size)
                {
                    continue;
                }
                const size_t entryBytes = static_cast<size_t>(list->NumberOfEntries) * list->SizeOfEntry;
                if (list->SizeOfHeader > size - directory.Location.Rva ||
                    entryBytes > size - directory.Location.Rva - list->SizeOfHeader)
                {
                    continue;
                }
                auto* entries = reinterpret_cast<std::byte*>(list) + list->SizeOfHeader;
                for (ULONG32 module = 0; module != list->NumberOfEntries; ++module)
                {
                    auto* entry = reinterpret_cast<MINIDUMP_UNLOADED_MODULE*>(
                        entries + static_cast<size_t>(module) * list->SizeOfEntry);
                    redact_minidump_string(base, size, entry->ModuleNameRva);
                }
            }
            else if (directory.StreamType == MemoryListStream)
            {
                valid = erase_minidump_memory_list(base, size, directory);
            }
            else if (directory.StreamType == Memory64ListStream)
            {
                valid = erase_minidump_memory64_list(base, size, directory);
            }
        }
    }

    UnmapViewOfFile(base);
    return valid;
}
} // namespace

bool write_dump(const HANDLE game, const Question& question, const pcstr path)
{
    const HMODULE library = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto write = library ? reinterpret_cast<decltype(&MiniDumpWriteDump)>(GetProcAddress(library, "MiniDumpWriteDump")) : nullptr;
    if (!write)
        return false;

    const HANDLE file =
        CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;

    // The copies are the reporter's: an earlier exception this one came of lies in the game and is not followed.
    EXCEPTION_RECORD record = question.exception;
    CONTEXT registers = question.registers;
    record.ExceptionRecord = nullptr;
    EXCEPTION_POINTERS pointers{&record, &registers};
    MINIDUMP_EXCEPTION_INFORMATION exception{question.thread, &pointers, FALSE};

    MINIDUMP_CALLBACK_INFORMATION callback{minidump_callback, nullptr};

    // MiniDumpWithFullMemoryInfo adds the map of the memory without its contents (privacy-neutral): it tells whether a
    // pointer led to freed, unmapped or guarded pages. MiniDumpWithDataSegs has no place here: a report says
    // contains_data_segments:false.
    const auto what = static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules |
        MiniDumpIgnoreInaccessibleMemory | MiniDumpWithFullMemoryInfo);
    const bool written = write(game, GetProcessId(game), file, what, question.kind == Kind::Crash ? &exception : nullptr,
                             nullptr, &callback) &&
        sanitize_minidump(file);
    CloseHandle(file);
    if (!written)
        DeleteFileA(path);
    return written;
}
} // namespace Report
