// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/save_extension_container.h"

#include "base/save_bytes.h"

#include <array>
#include <mutex>

namespace SaveExtensionContainer
{
namespace
{
constexpr u32 magic = 0x31564F53;
// The first 48 bytes remain byte-compatible with v1/v2; v3 freezes the directory contract.
constexpr u32 legacyVersion = 1;
constexpr u32 fixedChunkVersion = 2;
constexpr u32 directoryVersion = 3;
constexpr u16 legacyHelmetFilterChunkVersion = 1;
constexpr size_t legacyHeaderSize = 48;
constexpr size_t directoryHeaderSize = 88;
constexpr size_t directoryEntrySize = 32;
constexpr size_t directoryChecksumOffset = 80;
constexpr size_t headerChecksumOffset = 84;
constexpr u32 customDataPresent = 1u << 0;
constexpr u32 supportedContainerFlags = customDataPresent;
constexpr size_t maxContainerSize = 64ull * 1024 * 1024;
constexpr size_t maxChunkSize = 16ull * 1024 * 1024;
constexpr u32 maxChunkCount = 1024;

std::mutex loadedChunksMutex;
ChunkSnapshot loadedChunks = std::make_shared<const ChunkList>();

// Where the bytes of the next chunk begin.
constexpr size_t aligned(size_t offset) { return (offset + 7) & ~size_t{7}; }

bool range_fits(size_t offset, size_t size, size_t total)
{
    return offset <= total && size <= total - offset;
}

bool binding_matches(const Binding& stored, const FileSignature& actualScop, const FileSignature& actualScoc)
{
    return actualScop.present && stored.scop == actualScop && stored.scoc == actualScoc;
}

u32 header_checksum(std::span<const u8> header)
{
    xr_vector<u8> copy(header.begin(), header.end());
    SaveBytes::Writer(copy).write_at(headerChecksumOffset, u32{});
    return crc32(copy.data(), static_cast<u32>(copy.size()));
}

bool parse_legacy_binding(std::span<const u8> contents, Binding& binding, u32& version)
{
    SaveBytes::Reader reader(contents);
    u32 storedMagic = 0;
    reader.read(storedMagic, version, binding.saveId, binding.sourceSize, binding.compressedSize, binding.scop.size,
        binding.scop.checksum, binding.scoc.size, binding.scoc.checksum);
    if (!reader.good() || storedMagic != magic)
        return false;

    binding.scop.present = true;
    binding.scoc.present = binding.scoc.size != 0 || binding.scoc.checksum != 0;
    return true;
}

LoadResult parse_fixed_chunk(std::span<const u8> contents, Container& result)
{
    SaveBytes::Reader reader(contents.subspan(legacyHeaderSize));
    Chunk chunk;
    u16 count = 0;
    u32 expectedChecksum = 0;
    reader.read(chunk.type, chunk.version, count, expectedChecksum);
    constexpr size_t recordSize = 2 * sizeof(u16) + sizeof(u32);
    const std::span<const u8> records = reader.bytes(count * recordSize);
    if (!reader.good() || !reader.finished() || chunk.type != legacyHelmetFilterChunkType ||
        chunk.version != legacyHelmetFilterChunkVersion ||
        crc32(records.data(), static_cast<u32>(records.size())) != expectedChecksum)
    {
        return LoadResult::Invalid;
    }

    SaveBytes::Writer payload(chunk.payload);
    payload.write(u32{count});
    payload.write(records);
    result.chunks.emplace_back(std::move(chunk));
    return LoadResult::Valid;
}

LoadResult parse_directory(std::span<const u8> contents, Container& result)
{
    SaveBytes::Reader header(contents.subspan(legacyHeaderSize));
    u32 headerSize = 0;
    u32 flags = 0;
    u32 chunkCount = 0;
    u32 entrySize = 0;
    u64 directoryOffset = 0;
    u64 containerSize = 0;
    u32 expectedDirectoryChecksum = 0;
    u32 expectedHeaderChecksum = 0;
    header.read(headerSize, flags, chunkCount, entrySize, directoryOffset, containerSize, expectedDirectoryChecksum,
        expectedHeaderChecksum);
    if (!header.good() || headerSize != directoryHeaderSize ||
        flags & ~supportedContainerFlags || chunkCount > maxChunkCount || entrySize != directoryEntrySize ||
        containerSize != contents.size() || directoryOffset != directoryHeaderSize ||
        header_checksum(contents.first(headerSize)) != expectedHeaderChecksum)
    {
        return LoadResult::Invalid;
    }

    result.binding.scoc.present = !!(flags & customDataPresent);
    const size_t directoryStart = static_cast<size_t>(directoryOffset);
    const size_t directorySize = static_cast<size_t>(chunkCount) * directoryEntrySize;
    if (!range_fits(directoryStart, directorySize, contents.size()) ||
        crc32(contents.data() + directoryStart, static_cast<u32>(directorySize)) != expectedDirectoryChecksum)
    {
        return LoadResult::Invalid;
    }

    struct ParsedEntry
    {
        Chunk chunk;
        size_t offset{};
        size_t size{};
        u32 checksum{};
    };

    xr_vector<ParsedEntry> entries;
    entries.reserve(chunkCount);
    SaveBytes::Reader directory(contents.subspan(directoryStart, directorySize));
    for (u32 i = 0; i < chunkCount; ++i)
    {
        ParsedEntry entry;
        u64 payloadOffset = 0;
        u64 payloadSize = 0;
        u32 reserved = 0;
        directory.read(entry.chunk.type, entry.chunk.version, entry.chunk.flags, payloadOffset, payloadSize,
            entry.checksum, reserved);
        if (!directory.good() || !entry.chunk.type || !entry.chunk.version || reserved != 0 ||
            payloadSize > maxChunkSize || (payloadOffset & 7u) ||
            payloadOffset > std::numeric_limits<size_t>::max() || payloadSize > std::numeric_limits<size_t>::max())
        {
            return LoadResult::Invalid;
        }

        entry.offset = static_cast<size_t>(payloadOffset);
        entry.size = static_cast<size_t>(payloadSize);
        if (entry.offset < directoryStart + directorySize ||
            !range_fits(entry.offset, entry.size, contents.size()))
        {
            return LoadResult::Invalid;
        }
        entries.emplace_back(std::move(entry));
    }

    xr_vector<const ParsedEntry*> byType;
    xr_vector<const ParsedEntry*> byOffset;
    byType.reserve(entries.size());
    byOffset.reserve(entries.size());
    for (const ParsedEntry& entry : entries)
    {
        byType.push_back(&entry);
        byOffset.push_back(&entry);
    }

    std::sort(byType.begin(), byType.end(), [](const ParsedEntry* left, const ParsedEntry* right)
    {
        return left->chunk.type < right->chunk.type;
    });
    if (std::adjacent_find(byType.begin(), byType.end(), [](const ParsedEntry* left, const ParsedEntry* right)
        {
            return left->chunk.type == right->chunk.type;
        }) != byType.end())
    {
        return LoadResult::Invalid;
    }

    std::sort(byOffset.begin(), byOffset.end(), [](const ParsedEntry* left, const ParsedEntry* right)
    {
        return left->offset < right->offset;
    });
    for (size_t i = 1; i < byOffset.size(); ++i)
    {
        const ParsedEntry& previous = *byOffset[i - 1];
        if (previous.size && byOffset[i]->offset < previous.offset + previous.size)
            return LoadResult::Invalid;
    }

    result.chunks.reserve(entries.size());
    for (ParsedEntry& entry : entries)
    {
        if (crc32(contents.data() + entry.offset, static_cast<u32>(entry.size)) != entry.checksum)
        {
            ++result.skippedChunks;
            continue;
        }

        entry.chunk.payload.assign(
            contents.begin() + entry.offset, contents.begin() + entry.offset + entry.size);
        result.chunks.emplace_back(std::move(entry.chunk));
    }
    return LoadResult::Valid;
}
}

FileSignature make_signature(std::span<const u8> contents)
{
    FileSignature result;
    result.size = contents.size();
    result.checksum = crc32(contents.data(), static_cast<u32>(contents.size()));
    result.present = true;
    return result;
}

LoadResult load_detached(std::span<const u8> contents, Container& result)
{
    result = {};
    const size_t size = contents.size();
    if (size < legacyHeaderSize || size > maxContainerSize)
        return LoadResult::Invalid;

    u32 version = 0;
    if (!parse_legacy_binding(contents, result.binding, version))
        return LoadResult::Invalid;

    LoadResult parsed = LoadResult::Invalid;
    if (version == legacyVersion && size == legacyHeaderSize)
        parsed = LoadResult::Valid;
    else if (version == fixedChunkVersion)
        parsed = parse_fixed_chunk(contents, result);
    else if (version == directoryVersion)
        parsed = parse_directory(contents, result);
    if (parsed != LoadResult::Valid)
    {
        result.chunks.clear();
        result.skippedChunks = 0;
    }
    return parsed;
}

bool read_save_id(pcstr path, u64& saveId)
{
    saveId = 0;
    FILE* file = Platform::open_file(path, "rb");
    if (!file)
        return false;
    std::array<u8, 16> head{};
    const size_t got = fread(head.data(), 1, head.size(), file);
    fclose(file);
    SaveBytes::Reader reader({head.data(), got});
    u32 storedMagic = 0, version = 0;
    u64 storedId = 0;
    reader.read(storedMagic, version, storedId);
    if (!reader.good() || storedMagic != magic || version < legacyVersion || version > directoryVersion)
        return false;
    saveId = storedId;
    return true;
}

LoadResult load(std::span<const u8> contents,
    const FileSignature& actualScop, const FileSignature& actualScoc, Container& result)
{
    LoadResult parsed = load_detached(contents, result);
    if (parsed == LoadResult::Valid && !binding_matches(result.binding, actualScop, actualScoc))
        parsed = LoadResult::SignatureMismatch;

    if (parsed != LoadResult::Valid)
    {
        result.chunks.clear();
        result.skippedChunks = 0;
    }
    return parsed;
}

bool build(const Binding& binding, const ChunkList& chunks, xr_vector<u8>& result)
{
    result.clear();
    if (!binding.scop.present || (!binding.scoc.present && (binding.scoc.size || binding.scoc.checksum)) ||
        chunks.size() > maxChunkCount)
        return false;

    xr_vector<const Chunk*> ordered;
    ordered.reserve(chunks.size());
    size_t payloadSize = 0;
    for (const Chunk& chunk : chunks)
    {
        if (!chunk.type || !chunk.version || chunk.payload.size() > maxChunkSize)
            return false;
        ordered.push_back(&chunk);
        payloadSize += chunk.payload.size();
        if (payloadSize > maxContainerSize)
            return false;
    }

    std::sort(ordered.begin(), ordered.end(), [](const Chunk* left, const Chunk* right)
    {
        return left->type < right->type;
    });
    if (std::adjacent_find(ordered.begin(), ordered.end(), [](const Chunk* left, const Chunk* right)
        {
            return left->type == right->type;
        }) != ordered.end())
    {
        return false;
    }

    const size_t directorySize = ordered.size() * directoryEntrySize;
    const size_t initialPayloadOffset = directoryHeaderSize + directorySize;
    size_t containerSize = initialPayloadOffset;
    for (const Chunk* chunk : ordered)
    {
        containerSize = aligned(containerSize);
        if (chunk->payload.size() > maxContainerSize - containerSize)
            return false;
        containerSize += chunk->payload.size();
    }
    if (containerSize > maxContainerSize)
        return false;

    result.reserve(containerSize);
    SaveBytes::Writer writer(result);
    writer.write(magic);
    writer.write(directoryVersion);
    writer.write(binding.saveId);
    writer.write(binding.sourceSize);
    writer.write(binding.compressedSize);
    writer.write(binding.scop.size);
    writer.write(binding.scop.checksum);
    writer.write(binding.scoc.size);
    writer.write(binding.scoc.checksum);

    writer.write(static_cast<u32>(directoryHeaderSize));
    writer.write(binding.scoc.present ? customDataPresent : u32{});
    writer.write(static_cast<u32>(ordered.size()));
    writer.write(static_cast<u32>(directoryEntrySize));
    writer.write(static_cast<u64>(directoryHeaderSize));
    writer.write(static_cast<u64>(containerSize));
    // The checksums of the directory and of this header follow what they are of.
    writer.write(u32{});
    writer.write(u32{});

    size_t payloadOffset = initialPayloadOffset;
    for (const Chunk* chunk : ordered)
    {
        payloadOffset = aligned(payloadOffset);
        writer.write(chunk->type);
        writer.write(chunk->version);
        writer.write(chunk->flags);
        writer.write(static_cast<u64>(payloadOffset));
        writer.write(static_cast<u64>(chunk->payload.size()));
        writer.write(crc32(chunk->payload.data(), static_cast<u32>(chunk->payload.size())));
        writer.write(u32{});
        payloadOffset += chunk->payload.size();
    }
    for (const Chunk* chunk : ordered)
    {
        result.resize(aligned(result.size()));
        writer.write(chunk->payload);
    }

    writer.write_at(directoryChecksumOffset,
        crc32(result.data() + directoryHeaderSize, static_cast<u32>(directorySize)));
    writer.write_at(headerChecksumOffset, header_checksum(std::span(result).first(directoryHeaderSize)));
    return true;
}

const Chunk* find_chunk(const ChunkList& chunks, u32 type)
{
    const auto found = std::find_if(chunks.begin(), chunks.end(), [type](const Chunk& chunk)
    {
        return chunk.type == type;
    });
    return found == chunks.end() ? nullptr : &*found;
}

UpdateResult upsert_supported_chunk(ChunkList& chunks, Chunk replacement, u16 newestSupportedVersion)
{
    if (!replacement.type || !replacement.version || replacement.version > newestSupportedVersion)
        return UpdateResult::Invalid;

    auto found = chunks.end();
    for (auto current = chunks.begin(); current != chunks.end(); ++current)
    {
        if (current->type != replacement.type)
            continue;
        if (found != chunks.end())
            return UpdateResult::Duplicate;
        found = current;
    }

    if (found != chunks.end() && (found->version > newestSupportedVersion || found->flags))
        return UpdateResult::PreservedNewer;
    if (found != chunks.end() && replacement.version < found->version)
        return UpdateResult::Invalid;
    if (found == chunks.end())
        chunks.emplace_back(std::move(replacement));
    else
        *found = std::move(replacement);
    return UpdateResult::Updated;
}

UpdateResult erase_supported_chunk(ChunkList& chunks, u32 type, u16 newestSupportedVersion)
{
    if (!type || !newestSupportedVersion)
        return UpdateResult::Invalid;

    auto found = chunks.end();
    for (auto current = chunks.begin(); current != chunks.end(); ++current)
    {
        if (current->type != type)
            continue;
        if (found != chunks.end())
            return UpdateResult::Duplicate;
        found = current;
    }

    if (found == chunks.end())
        return UpdateResult::Updated;
    if (found->version > newestSupportedVersion || found->flags)
        return UpdateResult::PreservedNewer;
    chunks.erase(found);
    return UpdateResult::Updated;
}

void set_loaded_chunks(ChunkList chunks)
{
    std::lock_guard lock(loadedChunksMutex);
    loadedChunks = std::make_shared<const ChunkList>(std::move(chunks));
}

void clear_loaded_chunks()
{
    std::lock_guard lock(loadedChunksMutex);
    loadedChunks = std::make_shared<const ChunkList>();
}

ChunkSnapshot snapshot_loaded_chunks()
{
    std::lock_guard lock(loadedChunksMutex);
    return loadedChunks;
}

bool copy_loaded_chunk(u32 type, Chunk& result)
{
    std::lock_guard lock(loadedChunksMutex);
    const Chunk* found = find_chunk(*loadedChunks, type);
    if (!found)
        return false;
    result = *found;
    return true;
}
}
