// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The readers of packed data, of lines and of chunks: the same bytes in, the same out as of the released engine, for a file that
// was cut off as well.

#include "xrCore/xrCore.h"
#include "xrCore/lzhuf.h"

#include "check.h"

#include <format>
#include <vector>

namespace
{
std::vector<u8> sample(const int kind, const size_t size)
{
    tests::Random random{unsigned(kind + 7)};
    std::vector<u8> bytes(size);
    static constexpr char words[] = "[section]:parent\r\nkey = value, 0.25\r\n; note\r\n";
    for (size_t i = 0; i < size; ++i)
    {
        switch (kind)
        {
        case 0: bytes[i] = u8(random.next() >> 24); break; // noise
        case 1: bytes[i] = u8(words[(i + random.below(9) / 8) % (sizeof(words) - 1)]); break; // text
        case 2: bytes[i] = 0x20; break; // one value
        default: bytes[i] = u8(i / 300 + i % 7); break; // records
        }
    }
    return bytes;
}
} // namespace

// The packed form is what archives and levels hold: its bytes stay.
TEST(readers, lzh_packs_to_the_same_bytes)
{
    std::string text;
    for (int kind = 0; kind < 4; ++kind)
    {
        for (const size_t size : {size_t(1), size_t(59), size_t(60), size_t(61), size_t(4096), size_t(70000)})
        {
            std::vector<u8> source = sample(kind, size);
            u8* packed = nullptr;
            size_t packed_size = 0;
            _compressLZ(&packed, &packed_size, source.data(), source.size());
            text += std::format("{} {} {} {:08x}\n", kind, size, packed_size, crc32(packed, u32(packed_size)));

            u8* unpacked = nullptr;
            size_t unpacked_size = 0;
            CHECK(_decompressLZ(&unpacked, &unpacked_size, packed, packed_size));
            CHECK(unpacked_size == size && !memcmp(unpacked, source.data(), size), "kind %d size %zu", kind, size);
            xr_free(unpacked);
            xr_free(packed);
        }
    }
    tests::golden("readers/lzh.txt", text);
}

// How a text is cut into lines: scripts, configs and lists are read through it.
TEST(readers, lines_are_cut_the_same_way)
{
    static constexpr const char* texts[] = {
        "", "a", "a\n", "\n", "\r\n", "\r\n\r\nfirst\r\nsecond\r\n", "one\r\n\r\n\r\ntwo", "x\ry\nz\r\n", " \r\n \r\n", "tail\r\n\r\n",
    };
    std::string text;
    for (const char* source : texts)
    {
        IReader reader(const_cast<char*>(source), strlen(source));
        IReader same(const_cast<char*>(source), strlen(source));
        text += "text\n";
        while (!reader.eof())
        {
            char line[64];
            xr_string other;
            reader.r_string(line, sizeof(line));
            same.r_string(other);
            CHECK(other == line && same.tell() == reader.tell());
            text += "  ";
            for (const char* c = line; *c; ++c)
                text += *c >= ' ' ? std::string(1, *c) : std::format("<{}>", int(*c));
            text += std::format("| {}\n", reader.tell());
        }
    }
    tests::golden("readers/lines.txt", text);
}

// Mods ship cut files: what a reader finds in one is what it found when it was released.
TEST(readers, chunks_of_a_cut_file_are_found_as_released)
{
    CMemoryWriter file;
    file.w_chunk(1, const_cast<char*>("first"), 5);
    file.open_chunk(2);
    file.w_chunk(7, const_cast<char*>("inner"), 5);
    file.w_chunk(8 | CFS_CompressMark, const_cast<char*>("packed packed packed packed"), 27);
    file.close_chunk();
    file.w_chunk(3, const_cast<char*>("third"), 5);
    file.w_chunk(4 | CFS_CompressMark, const_cast<char*>("tail tail tail tail tail tail"), 29);

    std::string text;
    for (size_t size = 0; size <= file.size(); ++size)
    {
        IReader reader(file.pointer(), size);
        text += std::format("{}:", size);
        for (const u32 id : {3u, 1u, 2u, 4u, 5u, 2u})
        {
            bool compressed = false;
            const size_t found = reader.find_chunk(id, &compressed);
            text += found ? std::format(" {}={}@{}{}", id, found, reader.tell(), compressed ? "c" : "") : std::format(" {}=0", id);
        }
        text += "\n";
    }
    for (IReader whole(file.pointer(), file.size()); IReader* two = whole.open_chunk(2);)
    {
        u32 id = 0;
        for (IReader* it = two->open_chunk_iterator(id); it; it = two->open_chunk_iterator(id, it))
            text += std::format("{:x} {}\n", id, std::string(static_cast<const char*>(it->begin()), it->length()));
        two->close();
        break;
    }
    tests::golden("readers/chunks.txt", text);
}
