// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// An update pack: the cheapest ways to a file from what an installation holds.
//
// A release publishes one beside its archive (docs/dead-air/AUTO_UPDATE.md, "The update pack"), and
// a bundle one beside itself (CONTENT_BUNDLES.md). It is read by range: the head says how long the
// index is, the index lists files by hash and where the records lie that make them - the file packed
// whole, a patch from another file, the file in chunks. A pack is never trusted: whatever is made
// with it is checked against the hash the release's own manifest names, so a wrong pack costs bytes.
//
//   u8[8]  "GRZPACK1"
//   u32    bytes of the index as it lies, u32 bytes of the index unpacked
//   index  a Zstandard frame of UTF-8 lines
//   records
//
// Index lines, words apart by one space; a line with an unknown first word is skipped:
//
//   source <tag> <asset> <size>              the records after this line lie in another release's pack
//   file <sha256> <size>                     the file the next lines make
//   whole <offset> <packed>                  a frame of the whole file
//   image <offset> <packed> <sha256>         a patch between two builds of a program (ImagePatch.h)
//   bytes <offset> <packed> <sha256>         a frame made with the other file as its dictionary
//   chunks <offset> <packed> <count>         a table of chunks, and behind it their frames
//
// Little-endian. Offsets are from the beginning of the pack they lie in.

#include "ContentChunks.h"
#include "RangeStore.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace UpdatePack
{
using Bytes = std::span<const std::uint8_t>;

inline constexpr char Magic[] = "GRZPACK1";
inline constexpr std::uint32_t HeadBytes = 16;
inline constexpr std::uint32_t MaximumIndexBytes = 16u * 1024 * 1024;
// What is made in memory whole. A larger file is made of chunks, or fetched as it is.
inline constexpr std::uint64_t MaximumFile = 512ull * 1024 * 1024;

// The pack beside an asset.
std::string Name(const std::string& asset);

enum class Way : std::uint8_t
{
    Whole,
    Image,
    Bytes,
    Chunks
};

struct Record
{
    Way way{};
    std::uint32_t source{}; // of Index::sources
    std::uint64_t offset{};
    std::uint64_t packed{};
    std::uint32_t count{}; // chunks in the table
    std::string target;
    std::uint64_t size{}; // of the target
    std::string from;     // the other file of a patch
};

struct Source
{
    std::string tag;
    std::string asset;
    std::uint64_t size{};
};

struct Index
{
    // The first one is the pack the index was read from, without a name.
    std::vector<Source> sources;
    std::vector<Record> records; // by target
};

bool ParseHead(Bytes head, std::uint32_t& packed, std::uint32_t& unpacked);
bool ParseIndex(Bytes packed, std::uint32_t unpacked, std::uint64_t packSize, Index& index, std::string& error);

// The records that make this file.
std::span<const Record> RecordsOf(const Index& index, const std::string& target);

// The records to apply in order to make `target`, the cheapest way; empty when there is none.
struct Route
{
    std::vector<const Record*> records;
    std::uint64_t cost{};
};
// `cost` says what fetching a record costs now; what is here already costs nothing.
Route Cheapest(const Index& index, const std::string& target, const std::function<bool(const std::string&)>& held,
    const std::function<std::uint64_t(const Record&)>& cost);

// Makes the target of a whole or a patch record. `base` is the other file of a patch.
bool Make(const Record& record, Bytes data, Bytes base, std::vector<std::uint8_t>& output, std::string& error);

// A chunk table: the chunks of the target and where each one's frame lies.
struct Chunks
{
    ContentChunks::Map map;
    std::vector<std::uint64_t> places; // one more than chunks: the end of the last frame
};
inline constexpr std::uint32_t ChunkRecordBytes = 8 + ContentChunks::KeyBytes;
bool ParseChunks(const Record& record, Bytes table, std::uint64_t packSize, Chunks& chunks, std::string& error);

// The bytes of the pack that hold the chunks a segment of the target touches.
ByteRange FramesOf(const Chunks& chunks, const ContentChunks::Segment& segment);

// One frame into exactly `output`. A frame as long as its output is stored, not packed.
bool Unpack(Bytes frame, std::span<std::uint8_t> output);
} // namespace UpdatePack
