// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// A patch between two builds of a program (PE32+, x64).
//
// Two builds of one source differ in few functions and in thousands of addresses: everything that
// stands after a changed function moves, and every call and every reference to it changes with it.
// A patch that stores those fields costs as much as the code that really changed, many times over.
// So the patch says which runs of the old file the new one is made of, and the fields that hold
// addresses are worked out: a field's target is moved the way the run that holds the target was
// moved. What this does not predict right is corrected byte by byte, so nothing here has to be
// certain: a wrong guess costs bytes, never a wrong file.
//
// The finder of the fields runs on both sides, so it is part of the format: a change of what it
// finds is a new patch kind (UpdatePack.h), and the released clients keep theirs.

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ImagePatch
{
using Bytes = std::span<const std::uint8_t>;

struct Section
{
    std::uint32_t address{};
    std::uint32_t virtualSize{};
    std::uint32_t offset{};
    std::uint32_t fileSize{};
    bool code{};
};

struct Image
{
    std::uint64_t base{};
    // [begin, end) of the addresses that belong to sections.
    std::uint32_t addressBegin{};
    std::uint32_t addressEnd{};
    std::vector<Section> sections;
    // Data directories, by address.
    std::uint32_t exceptions{};
    std::uint32_t exceptionsSize{};
    std::uint32_t relocations{};
    std::uint32_t relocationsSize{};
    std::uint32_t resources{};
    std::uint32_t resourcesSize{};

    const Section* AtAddress(std::uint32_t address) const;
    const Section* AtOffset(std::uint32_t offset) const;
    // The file offset of an address; false where the section holds no bytes of the file.
    bool ToOffset(std::uint32_t address, std::uint32_t& offset) const;
};

bool ParseImage(Bytes file, Image& image);

enum class Field : std::uint8_t
{
    Relative, // s32 from the end of the field
    Address,  // u32 from the image base
    Pointer   // u64, relocated by the loader
};

struct Reference
{
    std::uint32_t offset{};
    Field field{};

    std::uint32_t Width() const { return field == Field::Pointer ? 8u : 4u; }
};

// The fields that hold addresses, by offset, none over another.
std::vector<Reference> FindReferences(Bytes file, const Image& image);

// The addresses the loader relocates, ascending; false when the table is not the one WriteRelocations writes.
bool ReadRelocations(Bytes file, const Image& image, std::vector<std::uint32_t>& addresses);
std::vector<std::uint8_t> WriteRelocations(const std::vector<std::uint32_t>& addresses);

// new[target, target + length) is old[source, ...) with its addresses moved.
struct Run
{
    std::uint32_t target{};
    std::uint32_t source{};
    std::uint32_t length{};
};

// Targets of [address, address + length) of the old image that moved by `shift` whatever the runs say.
struct Move
{
    std::uint32_t address{};
    std::uint32_t length{};
    std::int32_t shift{};
};

// Where the addresses of the old image are in the new one.
class AddressMap
{
public:
    // Runs lie within one section each.
    void Build(const Image& before, const Image& after, const std::vector<Run>& runs, const std::vector<Move>& moves);
    std::uint32_t operator()(std::uint32_t address) const;

private:
    struct Piece
    {
        std::uint32_t address{};
        std::uint32_t length{};
        std::int32_t shift{};
    };
    std::vector<Piece> m_pieces;
    std::vector<Move> m_moves;
    std::vector<std::uint32_t> m_sections;
};

// Writes the run into `output` with the references it holds moved.
void MoveRun(Bytes before, const Image& image, const Image& after, const std::vector<Reference>& references,
    const AddressMap& map, const Run& run, std::span<std::uint8_t> output);

// Where the relocated addresses of the old image are in the new one, as far as the runs say.
std::vector<std::uint32_t> PredictRelocations(const Image& before, const Image& after, const std::vector<Run>& runs,
    const std::vector<std::uint32_t>& relocated);

// The patch as separate streams, because each packs best by itself.
enum Stream : unsigned
{
    StreamControl,     // sizes, the new image's sections, the runs
    StreamMoves,       // the moves
    StreamRelocations, // relocated addresses the runs do not predict, toggled
    StreamExtra,       // bytes no run covers
    StreamPlaces,      // where the corrections are
    StreamCorrections, // what is added there
    StreamCount
};
using Streams = std::vector<std::uint8_t>[StreamCount];

// Everything a patch says, unpacked from its streams.
struct Patch
{
    std::uint32_t oldSize{};
    std::uint32_t newSize{};
    Image after; // base, sections and the relocation directory; the rest is not needed
    bool writesRelocations{};
    std::vector<Run> runs;
    std::vector<Move> moves;
};

void PutNumber(std::vector<std::uint8_t>& out, std::uint64_t value);
void PutSigned(std::vector<std::uint8_t>& out, std::int64_t value);

void WriteControl(const Patch& patch, Streams& streams);

// Builds the new file. False with a reason when the patch does not fit the old file or is damaged;
// whoever asked checks the hash of what came out.
bool Apply(Bytes before, const Streams& streams, std::vector<std::uint8_t>& output, std::string& error);

// The largest program a patch is made for.
inline constexpr std::uint32_t MaximumImage = 512u * 1024 * 1024;
} // namespace ImagePatch
