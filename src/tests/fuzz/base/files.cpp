// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Containers and packings: chunks, archives, packets.
#include "../fuzz.h"

#include "xrCore/Compression/rt_compressor.h"
#include "xrCore/Compression/rt_compressor_prefix.h"
#include "xrCore/lzhuf.h"
#include "xrCore/net_utils.h"

namespace
{
constexpr std::string_view words = "words and words and words and more words of a file that packs well, words and words";

void read_chunks(IReader& file, int depth)
{
    for (const u32 id : {0u, 1u, 2u, 666u})
        file.find_chunk(id);
    u32 id = 0;
    for (IReader* chunk = file.open_chunk_iterator(id); chunk; chunk = file.open_chunk_iterator(id, chunk))
    {
        string64 text;
        chunk->r_stringZ(text, sizeof(text));
        chunk->r_u32();
        xr_string line;
        chunk->r_string(line);
        chunk->rewind();
        if (depth)
            read_chunks(*chunk, depth - 1);
    }
}
} // namespace

FUZZ(chunks)
{
    fuzz::Stream file(bytes);
    read_chunks(file, 3);
}
SEEDS(chunks)
{
    CMemoryWriter file;
    file.open_chunk(1);
    file.open_chunk(0);
    file.w_stringZ("inside");
    file.w_u32(7);
    file.close_chunk();
    file.open_chunk(1);
    file.w_string("a line");
    file.close_chunk();
    file.close_chunk();
    file.w_chunk(2 | CFS_CompressMark, const_cast<char*>(words.data()), words.size());
    seeds.add(file);
}

FUZZ(lz)
{
    u8* unpacked = nullptr;
    size_t size = 0;
    if (_decompressLZ(&unpacked, &size, bytes.data(), bytes.size(), size_t(1) << 20))
        xr_free(unpacked);
}
SEEDS(lz)
{
    u8* packed = nullptr;
    size_t size = 0;
    _compressLZ(&packed, &size, words.data(), words.size());
    seeds.add(fuzz::Bytes(packed, size));
    xr_free(packed);
}

FUZZ(lzo)
{
    xr_vector<u8> unpacked(4096);
    rtc_decompress(unpacked.data(), unpacked.size(), bytes.data(), bytes.size());
    rtc_decompress_prefix(unpacked.data(), 100, bytes.data(), bytes.size());
}
SEEDS(lzo)
{
    xr_vector<u8> packed(rtc_csize(u32(words.size())));
    packed.resize(rtc_compress(packed.data(), packed.size(), words.data(), words.size()));
    seeds.add(fuzz::Bytes(packed));
}

// An archive is mounted, some of its files are read, and it goes.
FUZZ(archive)
{
    const std::string folder = fuzz::game_folder() + "database\\";
    fuzz::write(folder + "foreign.xdb", bytes);
    const size_t before = FS.m_archives.size();
    FS.rescan_path(folder.c_str(), true);
    FS_FileSet files;
    FS.file_list(files, "$game_data$");
    int opened = 0;
    for (const FS_File& file : files)
        if (++opened > 8)
            break;
        else if (IReader* reader = FS.r_open("$game_data$", file.name.c_str()))
            FS.r_close(reader);
    while (FS.m_archives.size() > before)
    {
        FS.unload_archive(FS.m_archives.back());
        xr_delete(FS.m_archives.back().header);
        FS.m_archives.pop_back();
    }
}
SEEDS(archive)
{
    const auto archive = [&](u32 mark, std::string_view header) {
        CMemoryWriter names, file;
        file.open_chunk(0);
        CLocatorAPI::archive_file_header(names, "scripts\\a.script", u32(words.size()), u32(words.size()), 0, u32(file.tell()));
        file.w(words.data(), words.size());
        xr_vector<u8> packed(rtc_csize(u32(words.size())));
        packed.resize(rtc_compress(packed.data(), packed.size(), words.data(), words.size()));
        CLocatorAPI::archive_file_header(names, "textures\\b.dds", u32(words.size()), u32(packed.size()), 0, u32(file.tell()));
        file.w(packed.data(), packed.size());
        CLocatorAPI::archive_file_header(names, "textures", 0, 0, 0, 0);
        file.close_chunk();
        file.w_chunk(1 | mark, names.pointer(), names.size());
        if (!header.empty())
            file.w_chunk(666, const_cast<char*>(header.data()), header.size());
        seeds.add(file);
    };
    archive(CFS_CompressMark, {});
    archive(0, "[header]\nauto_load = true\nentry_point = gamedata\n");
    archive(CFS_CompressMark, "[header]\nauto_load = true\nentry_point = $fs_root$\\gamedata\\\n");
}

FUZZ(packet)
{
    NET_Packet packet;
    packet.construct(bytes.data(), unsigned(std::min(bytes.size(), sizeof(packet.B.data))));
    u16 type;
    packet.r_begin(type);
    while (!packet.r_eof())
    {
        switch (packet.r_u8() % 8)
        {
        case 0: packet.r_u32(); break;
        case 1: packet.r_vec3(); break;
        case 2:
        {
            xr_string text;
            packet.r_stringZ(text);
            break;
        }
        case 3:
        {
            shared_str text;
            packet.r_stringZ(text);
            break;
        }
        case 4:
        {
            string64 text;
            packet.r_stringZ(text);
            break;
        }
        case 5: packet.r_advance(packet.r_u8()); break;
        case 6: packet.r_float_q16(-1.f, 1.f); break;
        case 7:
        {
            Fmatrix matrix;
            packet.r_matrix(matrix);
            break;
        }
        }
    }
}
SEEDS(packet)
{
    NET_Packet packet;
    packet.w_begin(1);
    for (u8 kind = 0; kind < 8; ++kind)
    {
        packet.w_u8(kind);
        packet.w_stringZ("a text of a packet");
    }
    seeds.add(fuzz::Bytes(packet.B.data, packet.B.count));
}
