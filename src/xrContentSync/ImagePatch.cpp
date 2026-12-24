// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "ImagePatch.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <iterator>
#include <queue>
#include <utility>

namespace
{
using ImagePatch::Bytes;

template <class T>
T load(const std::uint8_t* data)
{
    T value{};
    std::memcpy(&value, data, sizeof(value));
    return value;
}

template <class T>
void store(std::uint8_t* data, T value)
{
    std::memcpy(data, &value, sizeof(value));
}

// Little-endian base 128, reading never past the end.
class NumberReader
{
public:
    explicit NumberReader(const std::vector<std::uint8_t>& data) : m_data(data) {}

    std::uint64_t Take()
    {
        std::uint64_t value = 0;
        for (unsigned shift = 0; shift < 64; shift += 7)
        {
            if (m_position == m_data.size())
                break;
            const std::uint8_t byte = m_data[m_position++];
            value |= static_cast<std::uint64_t>(byte & 0x7f) << shift;
            if (!(byte & 0x80))
                return value;
        }
        m_failed = true;
        return 0;
    }

    std::int64_t TakeSigned()
    {
        const std::uint64_t value = Take();
        return static_cast<std::int64_t>(value >> 1) ^ -static_cast<std::int64_t>(value & 1);
    }

    // A number that has to fit below `limit`.
    std::uint32_t Take32(std::uint64_t limit)
    {
        const std::uint64_t value = Take();
        if (value > limit)
            m_failed = true;
        return m_failed ? 0 : static_cast<std::uint32_t>(value);
    }

    bool AtEnd() const { return m_position == m_data.size(); }
    bool Failed() const { return m_failed; }
    std::size_t Left() const { return m_data.size() - m_position; }

private:
    const std::vector<std::uint8_t>& m_data;
    std::size_t m_position{};
    bool m_failed{};
};

// One-byte opcodes that a ModRM byte follows, among those compilers emit with a memory operand.
constexpr auto TakesOperand = []
{
    std::array<bool, 256> table{};
    for (const unsigned group : {0x00u, 0x08u, 0x10u, 0x18u, 0x20u, 0x28u, 0x30u, 0x38u})
        for (unsigned index = 0; index != 4; ++index)
            table[group + index] = true;
    for (const unsigned opcode : {0x63u, 0x69u, 0x6bu, 0x80u, 0x81u, 0x83u, 0x84u, 0x85u, 0x86u, 0x87u, 0x88u, 0x89u, 0x8au,
             0x8bu, 0x8du, 0xc0u, 0xc1u, 0xc6u, 0xc7u, 0xd0u, 0xd1u, 0xd2u, 0xd3u, 0xd8u, 0xd9u, 0xdau, 0xdbu, 0xdcu, 0xddu,
             0xdeu, 0xdfu, 0xf6u, 0xf7u, 0xfeu, 0xffu})
        table[opcode] = true;
    return table;
}();

constexpr std::uint16_t RelocationPointer = 10; // IMAGE_REL_BASED_DIR64
constexpr std::uint32_t PageSize = 4096;
// Fewer addresses in a row than this inside code are taken for instructions, not for a jump table.
constexpr unsigned JumpTableEntries = 3;

bool operand_at(const std::uint8_t* code, std::uint32_t index)
{
    return (index >= 1 && TakesOperand[code[index - 1]]) || (index >= 2 && code[index - 2] == 0x0f) ||
        (index >= 3 && (code[index - 3] == 0x0f || code[index - 3] == 0xc5)) || (index >= 4 && code[index - 4] == 0xc4);
}

void find_in_code(Bytes file, const ImagePatch::Image& image, const ImagePatch::Section& section,
    std::vector<ImagePatch::Reference>& found)
{
    const std::uint8_t* code = file.data() + section.offset;
    const std::uint32_t size = section.fileSize;
    const std::uint32_t begin = section.address;
    const std::uint32_t end = section.address + std::max(section.virtualSize, section.fileSize);
    const auto in_code = [&](std::uint32_t address) { return address >= begin && address < end; };
    const auto target = [&](std::uint32_t field)
    { return section.address + field + 4 + static_cast<std::uint32_t>(load<std::int32_t>(code + field)); };

    for (std::uint32_t index = 0; index + 4 <= size;)
    {
        if (!((section.address + index) & 3))
        {
            unsigned entries = 0;
            while (index + entries * 4 + 4 <= size && in_code(load<std::uint32_t>(code + index + entries * 4)))
                ++entries;
            if (entries >= JumpTableEntries)
            {
                for (unsigned entry = 0; entry != entries; ++entry)
                    found.push_back({section.offset + index + entry * 4, ImagePatch::Field::Address});
                index += entries * 4;
                continue;
            }
        }

        const std::uint8_t byte = code[index];
        if ((byte == 0xe8 || byte == 0xe9) && index + 5 <= size && in_code(target(index + 1)))
        {
            found.push_back({section.offset + index + 1, ImagePatch::Field::Relative});
            index += 5;
        }
        else if (byte == 0x0f && index + 6 <= size && (code[index + 1] & 0xf0) == 0x80 && in_code(target(index + 2)))
        {
            found.push_back({section.offset + index + 2, ImagePatch::Field::Relative});
            index += 6;
        }
        else if ((byte & 0xc7) == 0x05 && index + 5 <= size && operand_at(code, index))
        {
            const std::uint32_t address = target(index + 1);
            if (address >= image.addressBegin && address < image.addressEnd)
            {
                found.push_back({section.offset + index + 1, ImagePatch::Field::Relative});
                index += 5;
            }
            else
                ++index;
        }
        else
            ++index;
    }
}

// The tables of C++ exceptions as the compiler packs them (its fourth version, ehdata4.h): byte
// streams, so the addresses in them stand at any offset and only reading the tables finds them.
class ExceptionTables
{
public:
    ExceptionTables(Bytes file, const ImagePatch::Image& image, std::vector<ImagePatch::Reference>& found)
        : m_file(file), m_image(image), m_found(found) {}

    void Read()
    {
        std::uint32_t table = 0;
        if (!m_image.exceptionsSize || !m_image.ToOffset(m_image.exceptions, table) ||
            static_cast<std::uint64_t>(table) + m_image.exceptionsSize > m_file.size())
            return;
        for (std::uint32_t entry = 0; entry + 12 <= m_image.exceptionsSize; entry += 12)
        {
            const std::size_t first = m_found.size();
            m_failed = false;
            Function(load<std::uint32_t>(m_file.data() + table + entry + 8));
            if (m_failed)
                m_found.resize(first);
        }
    }

private:
    static constexpr std::uint32_t MostEntries = 0x4000;
    // The first word of the tables of the older version, whose addresses are aligned.
    static constexpr std::uint32_t OlderTables = 0x19930520;

    std::uint8_t Byte(std::uint32_t& at)
    {
        if (at < m_file.size())
            return m_file[at++];
        m_failed = true;
        return 0;
    }

    // The low bits say how many bytes a number takes, one to five.
    std::uint32_t Number(std::uint32_t& at)
    {
        if (at + 5ull > m_file.size())
        {
            m_failed = true;
            return 0;
        }
        const std::uint8_t* data = m_file.data() + at;
        const unsigned length = std::min(std::countr_one(data[0]), 4) + 1;
        at += length;
        if (length == 5)
            return load<std::uint32_t>(data + 1);
        const std::uint32_t mask = length == 4 ? 0xffffffffu : (1u << length * 8) - 1;
        return (load<std::uint32_t>(data) & mask) >> length;
    }

    std::uint32_t Address(std::uint32_t& at)
    {
        if (at + 4ull > m_file.size())
        {
            m_failed = true;
            return 0;
        }
        const std::uint32_t address = load<std::uint32_t>(m_file.data() + at);
        if (address)
        {
            if (address < m_image.addressBegin || address >= m_image.addressEnd)
                m_failed = true;
            else
                m_found.push_back({at, ImagePatch::Field::Address});
        }
        at += 4;
        return address;
    }

    // Calls `entry` for every entry of the counted table an address leads to.
    template <class Entry>
    void Table(std::uint32_t address, const Entry& entry)
    {
        std::uint32_t at = 0;
        if (m_failed || !address)
            return;
        if (!m_image.ToOffset(address, at))
        {
            m_failed = true;
            return;
        }
        const std::uint32_t count = Number(at);
        m_failed |= count > MostEntries;
        for (std::uint32_t index = 0; index != count && !m_failed; ++index)
            entry(at);
    }

    void Function(std::uint32_t unwind)
    {
        std::uint32_t at = 0;
        if (unwind & 3 || !m_image.ToOffset(unwind, at) || at + 4ull > m_file.size())
            return;
        // Flags 1 and 2: a handler follows the codes, and what it is given.
        if (!(m_file[at] >> 3 & 3))
            return;
        at += 4 + (m_file[at + 2] + 1u & ~1u) * 2 + 4;
        std::uint32_t tables = 0;
        if (at + 4ull > m_file.size() || !m_image.ToOffset(load<std::uint32_t>(m_file.data() + at), tables) ||
            tables + 4ull > m_file.size() || (load<std::uint32_t>(m_file.data() + tables) & ~7u) == OlderTables)
            return;

        const std::uint8_t header = Byte(tables);
        if (header >> 7)
            return;
        if (header & 4)
            Number(tables);
        if (header & 8)
            Table(Address(tables), [&](std::uint32_t& entry)
            {
                const std::uint32_t kind = Number(entry) & 3;
                if (kind)
                    Address(entry);
                if (kind == 1 || kind == 2)
                    Number(entry);
            });
        if (header & 16)
            Table(Address(tables), [&](std::uint32_t& entry)
            {
                Number(entry);
                Number(entry);
                Number(entry);
                Table(Address(entry), [&](std::uint32_t& handler) { Handler(handler); });
            });
        const std::uint32_t states = Address(tables);
        if (header & 2)
            Table(states, [&](std::uint32_t& entry)
            {
                Address(entry);
                Address(entry);
            });
    }

    void Handler(std::uint32_t& at)
    {
        const std::uint8_t header = Byte(at);
        if (header & 1)
            Number(at);
        if (header & 2)
            Address(at);
        if (header & 4)
            Number(at);
        Address(at);
        for (unsigned count = header >> 4 & 3; count; --count)
            header & 8 ? Address(at) : Number(at);
    }

    Bytes m_file;
    const ImagePatch::Image& m_image;
    std::vector<ImagePatch::Reference>& m_found;
    bool m_failed{};
};
} // namespace

namespace ImagePatch
{
const Section* Image::AtAddress(std::uint32_t address) const
{
    for (const Section& section : sections)
    {
        if (address >= section.address && address - section.address < std::max(section.virtualSize, section.fileSize))
            return &section;
    }
    return nullptr;
}

const Section* Image::AtOffset(std::uint32_t offset) const
{
    for (const Section& section : sections)
    {
        if (offset >= section.offset && offset - section.offset < section.fileSize)
            return &section;
    }
    return nullptr;
}

bool Image::ToOffset(std::uint32_t address, std::uint32_t& offset) const
{
    const Section* section = AtAddress(address);
    if (!section || address - section->address >= section->fileSize)
        return false;
    offset = section->offset + (address - section->address);
    return true;
}

bool ParseImage(Bytes file, Image& image)
{
    image = {};
    if (file.size() < 0x200 || file.size() > MaximumImage || load<std::uint16_t>(file.data()) != 0x5a4d)
        return false;
    const std::uint32_t header = load<std::uint32_t>(file.data() + 0x3c);
    if (header > file.size() - 0x108 || load<std::uint32_t>(file.data() + header) != 0x4550)
        return false;
    const std::uint8_t* coff = file.data() + header + 4;
    const std::uint8_t* optional = coff + 20;
    const std::uint16_t sectionCount = load<std::uint16_t>(coff + 2);
    const std::uint16_t optionalSize = load<std::uint16_t>(coff + 16);
    if (load<std::uint16_t>(coff) != 0x8664 || load<std::uint16_t>(optional) != 0x20b || optionalSize < 112 ||
        !sectionCount || sectionCount > 96)
        return false;
    const std::uint64_t table = static_cast<std::uint64_t>(header) + 24 + optionalSize;
    if (table + sectionCount * 40ull > file.size())
        return false;

    image.base = load<std::uint64_t>(optional + 24);
    const std::uint32_t directories = std::min<std::uint32_t>(load<std::uint32_t>(optional + 108), (optionalSize - 112u) / 8);
    const auto directory = [&](std::uint32_t index, std::uint32_t& address, std::uint32_t& size)
    {
        if (index >= directories)
            return;
        address = load<std::uint32_t>(optional + 112 + index * 8);
        size = load<std::uint32_t>(optional + 116 + index * 8);
    };
    directory(2, image.resources, image.resourcesSize);
    directory(3, image.exceptions, image.exceptionsSize);
    directory(5, image.relocations, image.relocationsSize);

    image.addressBegin = MaximumImage;
    for (std::uint32_t index = 0; index != sectionCount; ++index)
    {
        const std::uint8_t* record = file.data() + table + index * 40;
        Section section;
        section.virtualSize = load<std::uint32_t>(record + 8);
        section.address = load<std::uint32_t>(record + 12);
        section.fileSize = load<std::uint32_t>(record + 16);
        section.offset = load<std::uint32_t>(record + 20);
        section.code = (load<std::uint32_t>(record + 36) & 0x20000000u) != 0;
        if (section.address > MaximumImage || section.virtualSize > MaximumImage ||
            static_cast<std::uint64_t>(section.offset) + section.fileSize > file.size())
            return false;
        image.addressBegin = std::min(image.addressBegin, section.address);
        image.addressEnd = std::max(image.addressEnd, section.address + std::max(section.virtualSize, section.fileSize));
        image.sections.push_back(section);
    }
    std::ranges::sort(image.sections, {}, &Section::address);
    return true;
}

bool ReadRelocations(Bytes file, const Image& image, std::vector<std::uint32_t>& addresses)
{
    addresses.clear();
    std::uint32_t offset = 0;
    std::uint32_t last = 0;
    if (!image.relocationsSize || !image.ToOffset(image.relocations, offset) ||
        static_cast<std::uint64_t>(offset) + image.relocationsSize > file.size())
        return false;
    const std::uint8_t* data = file.data() + offset;
    for (std::uint32_t position = 0; position + 8 <= image.relocationsSize;)
    {
        const std::uint32_t page = load<std::uint32_t>(data + position);
        const std::uint32_t size = load<std::uint32_t>(data + position + 4);
        if (size < 8 || size > image.relocationsSize - position || size & 3 || page > MaximumImage)
            return false;
        for (std::uint32_t entry = 8; entry != size; entry += 2)
        {
            const std::uint16_t value = load<std::uint16_t>(data + position + entry);
            if (!value)
                continue;
            const std::uint32_t address = page + (value & 0xfff);
            if (value >> 12 != RelocationPointer || (!addresses.empty() && address <= last))
                return false;
            addresses.push_back(last = address);
        }
        position += size;
    }
    const std::vector<std::uint8_t> written = WriteRelocations(addresses);
    return written.size() == image.relocationsSize && !std::memcmp(written.data(), data, written.size());
}

std::vector<std::uint8_t> WriteRelocations(const std::vector<std::uint32_t>& addresses)
{
    std::vector<std::uint8_t> out;
    out.reserve(addresses.size() * 2 + addresses.size() / 32);
    for (std::size_t first = 0; first != addresses.size();)
    {
        const std::uint32_t page = addresses[first] & ~(PageSize - 1);
        std::size_t last = first;
        while (last != addresses.size() && addresses[last] - page < PageSize)
            ++last;
        const std::size_t entries = (last - first + 1) & ~std::size_t{1};
        const std::size_t block = out.size();
        out.resize(block + 8 + entries * 2);
        store<std::uint32_t>(out.data() + block, page);
        store<std::uint32_t>(out.data() + block + 4, static_cast<std::uint32_t>(8 + entries * 2));
        for (std::size_t index = first; index != last; ++index)
            store<std::uint16_t>(out.data() + block + 8 + (index - first) * 2,
                static_cast<std::uint16_t>(RelocationPointer << 12 | (addresses[index] - page)));
        first = last;
    }
    return out;
}

std::vector<Reference> FindReferences(Bytes file, const Image& image)
{
    const auto drop_overlapping = [](std::vector<Reference>& references)
    {
        std::ranges::sort(references, {}, [](const Reference& reference) { return std::pair{reference.offset, reference.Width()}; });
        std::uint32_t end = 0;
        std::erase_if(references, [&](const Reference& reference)
        {
            if (reference.offset < end)
                return true;
            end = reference.offset + reference.Width();
            return false;
        });
    };

    // What the file itself says is an address.
    std::vector<Reference> known;
    ExceptionTables(file, image, known).Read();
    std::vector<std::uint32_t> relocated;
    if (ReadRelocations(file, image, relocated))
    {
        for (const std::uint32_t address : relocated)
        {
            std::uint32_t offset = 0;
            if (image.ToOffset(address, offset) && offset + 8ull <= file.size() &&
                load<std::uint64_t>(file.data() + offset) - image.base < image.addressEnd)
                known.push_back({offset, Field::Pointer});
        }
    }
    drop_overlapping(known);

    // What looks like one.
    std::vector<Reference> seen;
    for (const Section& section : image.sections)
    {
        if (section.code)
        {
            find_in_code(file, image, section, seen);
            continue;
        }
        // Tables of the exception handling, of the run-time types and of the loader hold addresses
        // from the image base, aligned; a small number is no address, because no section lies there.
        for (std::uint32_t index = 0; index + 4 <= section.fileSize; index += 4)
        {
            const std::uint32_t address = section.address + index;
            if ((address - image.relocations < image.relocationsSize) || (address - image.resources < image.resourcesSize))
                continue;
            const std::uint32_t value = load<std::uint32_t>(file.data() + section.offset + index);
            if (value >= image.addressBegin && value < image.addressEnd)
                seen.push_back({section.offset + index, Field::Address});
        }
    }
    drop_overlapping(seen);

    std::vector<Reference> all;
    all.reserve(known.size() + seen.size());
    std::size_t next = 0;
    for (const Reference& reference : seen)
    {
        while (next != known.size() && known[next].offset + known[next].Width() <= reference.offset)
            all.push_back(known[next++]);
        if (next == known.size() || reference.offset + reference.Width() <= known[next].offset)
            all.push_back(reference);
    }
    all.insert(all.end(), known.begin() + static_cast<std::ptrdiff_t>(next), known.end());
    return all;
}

void AddressMap::Build(const Image& before, const Image& after, const std::vector<Run>& runs, const std::vector<Move>& moves)
{
    m_pieces.clear();
    m_moves = moves;
    m_sections.clear();
    for (const Section& section : before.sections)
        m_sections.push_back(section.address);

    std::vector<Piece> all;
    all.reserve(runs.size());
    for (const Run& run : runs)
    {
        const Section* source = before.AtOffset(run.source);
        const Section* target = after.AtOffset(run.target);
        if (!source || !target)
            continue;
        const std::uint32_t from = source->address + (run.source - source->offset);
        const std::uint32_t to = target->address + (run.target - target->offset);
        all.push_back({from, run.length, static_cast<std::int32_t>(to - from)});
    }
    std::ranges::stable_sort(all, {}, &Piece::address);

    // Where runs share old bytes, the longest one says where they went.
    const auto shorter = [&](std::size_t left, std::size_t right)
    { return all[left].length != all[right].length ? all[left].length < all[right].length : left > right; };
    std::priority_queue<std::size_t, std::vector<std::size_t>, decltype(shorter)> open(shorter);
    std::size_t next = 0;
    std::uint32_t position = 0;
    while (next != all.size() || !open.empty())
    {
        while (!open.empty() && all[open.top()].address + all[open.top()].length <= position)
            open.pop();
        if (open.empty())
        {
            if (next == all.size())
                break;
            position = std::max(position, all[next].address);
        }
        while (next != all.size() && all[next].address <= position)
            open.push(next++);
        if (open.empty())
            continue;
        const Piece& best = all[open.top()];
        const std::uint32_t bestEnd = best.address + best.length;
        const std::uint32_t end = next != all.size() ? std::min(bestEnd, all[next].address) : bestEnd;
        if (end > position)
        {
            if (!m_pieces.empty() && m_pieces.back().shift == best.shift &&
                m_pieces.back().address + m_pieces.back().length == position)
                m_pieces.back().length += end - position;
            else
                m_pieces.push_back({position, end - position, best.shift});
        }
        position = std::max(position, end);
    }
}

std::uint32_t AddressMap::operator()(std::uint32_t address) const
{
    const auto move = std::ranges::upper_bound(m_moves, address, {}, &Move::address);
    if (move != m_moves.begin() && address - std::prev(move)->address < std::prev(move)->length)
        return address + static_cast<std::uint32_t>(std::prev(move)->shift);

    if (m_pieces.empty())
        return address;
    // What no run holds moved with the run before it in the same section, or else with the next one.
    auto piece = std::ranges::upper_bound(m_pieces, address, {}, &Piece::address);
    if (piece == m_pieces.begin())
        return address + static_cast<std::uint32_t>(piece->shift);
    const Piece& before = *std::prev(piece);
    if (address - before.address >= before.length && piece != m_pieces.end())
    {
        const auto section = std::ranges::upper_bound(m_sections, address);
        if (section != m_sections.begin() && before.address < *std::prev(section))
            return address + static_cast<std::uint32_t>(piece->shift);
    }
    return address + static_cast<std::uint32_t>(before.shift);
}

void MoveRun(Bytes before, const Image& image, const Image& after, const std::vector<Reference>& references,
    const AddressMap& map, const Run& run, std::span<std::uint8_t> output)
{
    std::memcpy(output.data() + run.target, before.data() + run.source, run.length);
    const Section* source = image.AtOffset(run.source);
    const Section* target = after.AtOffset(run.target);
    if (!source || !target)
        return;

    const std::uint32_t end = run.source + run.length;
    for (auto reference = std::ranges::lower_bound(references, run.source, {}, &Reference::offset);
         reference != references.end() && reference->offset + reference->Width() <= end; ++reference)
    {
        const std::uint8_t* field = before.data() + reference->offset;
        std::uint8_t* moved = output.data() + run.target + (reference->offset - run.source);
        switch (reference->field)
        {
        case Field::Relative:
        {
            const std::uint32_t next = source->address + (reference->offset - source->offset) + 4;
            const std::uint32_t nextMoved = target->address + (static_cast<std::uint32_t>(moved - output.data()) - target->offset) + 4;
            store<std::uint32_t>(moved, map(next + load<std::uint32_t>(field)) - nextMoved);
            break;
        }
        case Field::Address: store<std::uint32_t>(moved, map(load<std::uint32_t>(field))); break;
        case Field::Pointer:
            store<std::uint64_t>(moved, after.base + map(static_cast<std::uint32_t>(load<std::uint64_t>(field) - image.base)));
            break;
        }
    }
}

void PutNumber(std::vector<std::uint8_t>& out, std::uint64_t value)
{
    for (; value >= 0x80; value >>= 7)
        out.push_back(static_cast<std::uint8_t>(value | 0x80));
    out.push_back(static_cast<std::uint8_t>(value));
}

void PutSigned(std::vector<std::uint8_t>& out, std::int64_t value)
{
    PutNumber(out, static_cast<std::uint64_t>(value) << 1 ^ static_cast<std::uint64_t>(value >> 63));
}

void WriteControl(const Patch& patch, Streams& streams)
{
    std::vector<std::uint8_t>& control = streams[StreamControl];
    PutNumber(control, patch.oldSize);
    PutNumber(control, patch.newSize);
    PutNumber(control, patch.after.base);
    PutNumber(control, patch.writesRelocations);
    PutNumber(control, patch.after.relocations);
    PutNumber(control, patch.after.relocationsSize);
    PutNumber(control, patch.after.sections.size());
    for (const Section& section : patch.after.sections)
    {
        PutNumber(control, section.address);
        PutNumber(control, section.virtualSize);
        PutNumber(control, section.offset);
        PutNumber(control, section.fileSize);
    }
    PutNumber(control, patch.runs.size());
    std::uint32_t target = 0;
    std::uint32_t source = 0;
    for (const Run& run : patch.runs)
    {
        PutNumber(control, run.target - target);
        PutSigned(control, static_cast<std::int64_t>(run.source) - source);
        PutNumber(control, run.length);
        target = run.target + run.length;
        source = run.source + run.length;
    }

    std::vector<std::uint8_t>& moves = streams[StreamMoves];
    std::uint32_t address = 0;
    std::int32_t shift = 0;
    for (const Move& move : patch.moves)
    {
        PutNumber(moves, move.address - address);
        PutNumber(moves, move.length);
        PutSigned(moves, static_cast<std::int64_t>(move.shift) - shift);
        address = move.address + move.length;
        shift = move.shift;
    }
}

bool Apply(Bytes before, const Streams& streams, std::vector<std::uint8_t>& output, std::string& error)
{
    error = "the patch is damaged";
    Patch patch;
    NumberReader control(streams[StreamControl]);
    patch.oldSize = control.Take32(MaximumImage);
    patch.newSize = control.Take32(MaximumImage);
    patch.after.base = control.Take();
    patch.writesRelocations = control.Take() != 0;
    patch.after.relocations = control.Take32(MaximumImage);
    patch.after.relocationsSize = control.Take32(MaximumImage);
    patch.after.sections.resize(control.Take32(96));
    for (Section& section : patch.after.sections)
    {
        section.address = control.Take32(MaximumImage);
        section.virtualSize = control.Take32(MaximumImage);
        section.offset = control.Take32(patch.newSize);
        section.fileSize = control.Take32(patch.newSize - section.offset);
    }

    Image image;
    if (control.Failed() || patch.oldSize != before.size() || !ParseImage(before, image))
    {
        error = "the patch is for another file";
        return false;
    }

    // The runs are ascending in the new file and each lies inside both files, within a section or
    // outside all of them.
    const std::uint32_t runCount = control.Take32(control.Left() / 3 + 1);
    patch.runs.reserve(runCount);
    std::uint64_t target = 0;
    std::int64_t source = 0;
    const auto whole = [](const Image& side, std::uint32_t offset, std::uint32_t length)
    {
        const Section* section = side.AtOffset(offset);
        return !section || length <= section->fileSize - (offset - section->offset);
    };
    for (std::uint32_t index = 0; index != runCount; ++index)
    {
        target += control.Take32(patch.newSize);
        source += control.TakeSigned();
        const std::uint32_t length = control.Take32(patch.newSize);
        if (control.Failed() || !length || target + length > patch.newSize || source < 0 ||
            static_cast<std::uint64_t>(source) + length > before.size())
            return false;
        const Run run{static_cast<std::uint32_t>(target), static_cast<std::uint32_t>(source), length};
        if (!whole(image, run.source, length) || !whole(patch.after, run.target, length))
            return false;
        patch.runs.push_back(run);
        target += length;
        source += length;
    }

    NumberReader moves(streams[StreamMoves]);
    std::uint64_t address = 0;
    std::int64_t shift = 0;
    while (!moves.AtEnd())
    {
        address += moves.Take32(MaximumImage);
        const std::uint32_t length = moves.Take32(MaximumImage);
        shift += moves.TakeSigned();
        if (moves.Failed() || address + length > 2ull * MaximumImage || shift != static_cast<std::int32_t>(shift))
            return false;
        patch.moves.push_back({static_cast<std::uint32_t>(address), length, static_cast<std::int32_t>(shift)});
        address += length;
    }

    const std::vector<Reference> references = FindReferences(before, image);
    AddressMap map;
    map.Build(image, patch.after, patch.runs, patch.moves);

    output.assign(patch.newSize, 0);
    const std::vector<std::uint8_t>& extra = streams[StreamExtra];
    std::size_t taken = 0;
    std::uint32_t position = 0;
    const auto fill = [&](std::uint32_t end)
    {
        const std::size_t count = end - position;
        if (count > extra.size() - taken)
            return false;
        std::copy_n(extra.begin() + static_cast<std::ptrdiff_t>(taken), count, output.begin() + position);
        taken += count;
        return true;
    };
    for (const Run& run : patch.runs)
    {
        if (!fill(run.target))
            return false;
        MoveRun(before, image, patch.after, references, map, run, output);
        position = run.target + run.length;
    }
    if (!fill(patch.newSize) || taken != extra.size())
        return false;

    NumberReader places(streams[StreamPlaces]);
    const std::vector<std::uint8_t>& corrections = streams[StreamCorrections];
    std::size_t corrected = 0;
    std::uint64_t place = 0;
    while (!places.AtEnd())
    {
        place += places.Take32(patch.newSize);
        const std::uint32_t count = places.Take32(patch.newSize);
        if (places.Failed() || place + count > patch.newSize || count > corrections.size() - corrected)
            return false;
        for (std::uint32_t index = 0; index != count; ++index)
            output[static_cast<std::size_t>(place) + index] += corrections[corrected + index];
        corrected += count;
        place += count;
    }
    if (corrected != corrections.size())
        return false;

    if (patch.writesRelocations)
    {
        // The table of the new file is the old one moved, and what that does not predict toggled.
        std::vector<std::uint32_t> relocated;
        if (!ReadRelocations(before, image, relocated))
            return false;
        std::vector<std::uint32_t> predicted = PredictRelocations(image, patch.after, patch.runs, relocated);
        NumberReader toggles(streams[StreamRelocations]);
        std::vector<std::uint32_t> toggled;
        std::uint64_t at = 0;
        while (!toggles.AtEnd())
        {
            at += toggles.Take32(MaximumImage);
            if (toggles.Failed() || at > MaximumImage)
                return false;
            toggled.push_back(static_cast<std::uint32_t>(at));
        }
        std::vector<std::uint32_t> result;
        std::ranges::set_symmetric_difference(predicted, toggled, std::back_inserter(result));
        const std::vector<std::uint8_t> table = WriteRelocations(result);
        std::uint32_t offset = 0;
        if (table.size() != patch.after.relocationsSize || !patch.after.ToOffset(patch.after.relocations, offset) ||
            table.size() > patch.newSize - offset)
            return false;
        std::ranges::copy(table, output.begin() + offset);
    }
    error.clear();
    return true;
}

std::vector<std::uint32_t> PredictRelocations(const Image& before, const Image& after, const std::vector<Run>& runs,
    const std::vector<std::uint32_t>& relocated)
{
    std::vector<std::uint32_t> predicted;
    predicted.reserve(relocated.size());
    for (const Run& run : runs)
    {
        const Section* source = before.AtOffset(run.source);
        const Section* target = after.AtOffset(run.target);
        if (!source || !target)
            continue;
        const std::uint32_t begin = source->address + (run.source - source->offset);
        const std::uint32_t moved = target->address + (run.target - target->offset);
        for (auto address = std::ranges::lower_bound(relocated, begin);
             address != relocated.end() && *address - begin + 8 <= run.length; ++address)
            predicted.push_back(*address - begin + moved);
    }
    std::ranges::sort(predicted);
    predicted.erase(std::ranges::unique(predicted).begin(), predicted.end());
    return predicted;
}
} // namespace ImagePatch
