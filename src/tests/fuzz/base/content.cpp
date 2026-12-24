// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the updaters read: downloaded or half-written files.
#include "../fuzz.h"

#include "xrContentSync/ContentChunks.h"
#include "xrContentSync/ContentManifest.h"
#include "xrContentSync/ContentState.h"
#include "xrContentSync/ImagePatch.h"
#include "xrContentSync/UpdatePack.h"

namespace
{
const std::string hash(64, 'a');

// Pieces of an input, each behind its length.
std::vector<fuzz::Bytes> pieces_of(fuzz::Bytes bytes, size_t count)
{
    std::vector<fuzz::Bytes> pieces(count);
    for (fuzz::Bytes& piece : pieces)
    {
        if (bytes.size() < 2)
            break;
        const size_t length = std::min<size_t>(bytes[0] | bytes[1] << 8, bytes.size() - 2);
        piece = bytes.subspan(2, length);
        bytes = bytes.subspan(2 + length);
    }
    return pieces;
}
void piece(CMemoryWriter& file, fuzz::Bytes bytes)
{
    file.w_u16(u16(bytes.size()));
    file.w(bytes.data(), bytes.size());
}
} // namespace

FUZZ(content_manifest)
{
    ContentManifest::Manifest manifest;
    std::string error;
    if (ContentManifest::Parse(fuzz::text(bytes), manifest, error))
        manifest.ContentIdMatches();
}
SEEDS(content_manifest)
{
    seeds.add("schema=" + std::string(ContentManifest::SchemaContent) + "\nversion=1.6.8\ncontent-id=" + hash + "\nrepo=nobody/game\n[bundles]\n" +
        hash + "\t100\txtra_dead_air_x64_content_sounds_01_" + hash.substr(0, 16) + ".xdb0\tcontent-1.6.8\n[deltas]\n" + hash + "\t" + hash +
        "\t10\ta.delta\tcontent-1.6.8\n");
}

FUZZ(game_files)
{
    ContentManifest::Manifest manifest;
    std::string error;
    ContentManifest::AddGame(fuzz::text(bytes), manifest, error);
}
SEEDS(game_files)
{
    seeds.add("schema=" + std::string(ContentManifest::SchemaGame) + "\ngame=0.98b\nrelease=game-0.98b\n[files]\n" + hash +
        "\t100\tdatabase/levels.xdb0\n" + hash + "\t5\tfsgame.ltx\n");
}

FUZZ(chunk_map)
{
    ContentChunks::Map map;
    std::string error;
    ContentChunks::ParseMap(bytes.data(), bytes.size(), map, error);
}
SEEDS(chunk_map)
{
    ContentChunks::Map map;
    map.targetHash = hash;
    map.targetSize = 100;
    map.chunks.push_back({});
    map.chunks.back().length = 100;
    const std::string path = fuzz::game_folder() + "map.chunks";
    std::string error;
    ContentChunks::WriteMap(Platform::native_path(path.c_str()), map, error);
    if (IReader* file = FS.r_open(path.c_str()))
    {
        seeds.add(fuzz::Bytes(static_cast<const u8*>(file->begin()), file->length()));
        FS.r_close(file);
    }
}

FUZZ(update_pack)
{
    std::uint32_t packed = 0, unpacked = 0;
    UpdatePack::ParseHead(bytes, packed, unpacked);
    UpdatePack::Index index;
    std::string error;
    if (!UpdatePack::ParseIndex(bytes, u32(bytes.size()), 1000, index, error))
        return;
    for (const UpdatePack::Record& record : index.records)
    {
        UpdatePack::RecordsOf(index, record.target);
        UpdatePack::Cheapest(index, record.target, [](const std::string&) { return true; }, [](const UpdatePack::Record& r) { return r.packed; });
        UpdatePack::Chunks chunks;
        UpdatePack::ParseChunks(record, bytes, 1000, chunks, error);
        std::vector<std::uint8_t> output;
        UpdatePack::Make(record, bytes, bytes, output, error);
    }
}
SEEDS(update_pack)
{
    const std::string from(64, 'b');
    seeds.add("file " + hash + " 40\nwhole 0 40\nimage 40 60 " + from + "\nbytes 100 20 " + from + "\nchunks 120 200 2\nsource 1.6.7 a.pack 500\nfile " +
        from + " 40\nwhole 10 40\n");
    CMemoryWriter head;
    head.w("GRZPACK1", 8);
    head.w_u32(100);
    head.w_u32(200);
    seeds.add(head);
}

// A patch of a program: what is installed, then the streams of the patch.
FUZZ(image_patch)
{
    const std::vector<fuzz::Bytes> pieces = pieces_of(bytes, 1 + ImagePatch::StreamCount);
    ImagePatch::Image image;
    std::vector<std::uint32_t> addresses;
    if (ImagePatch::ParseImage(pieces[0], image))
        ImagePatch::ReadRelocations(pieces[0], image, addresses);
    ImagePatch::Streams streams;
    for (unsigned i = 0; i < ImagePatch::StreamCount; ++i)
        streams[i].assign(pieces[i + 1].begin(), pieces[i + 1].end());
    std::vector<std::uint8_t> output;
    std::string error;
    ImagePatch::Apply(pieces[0], streams, output, error);
}
SEEDS(image_patch)
{
    // A program of one section of code, and the patch that leaves it as it is.
    xr_vector<u8> program(0x400);
    const auto put = [&program](size_t at, auto value) { memcpy(program.data() + at, &value, sizeof(value)); };
    put(0, u16(0x5a4d));
    put(0x3c, u32(0x40));
    put(0x40, u32(0x4550));
    put(0x44, u16(0x8664));
    put(0x46, u16(1));
    put(0x54, u16(240));
    put(0x58, u16(0x20b));
    put(0x58 + 24, u64(0x140000000));
    put(0x58 + 108, u32(16));
    put(0x58 + 112 + 5 * 8, u32(0x1100));
    put(0x58 + 116 + 5 * 8, u32(12));
    for (const auto& [at, value] : {std::pair{8, 0x200}, {12, 0x1000}, {16, 0x200}, {20, 0x200}, {36, 0x20000000}})
        put(0x58 + 240 + at, value);
    const u8 code[] = {0x48, 0x8d, 0x05, 0x10, 0, 0, 0, 0xe8, 0x20, 0, 0, 0, 0xc3};
    memcpy(program.data() + 0x200, code, sizeof(code));
    put(0x300, u32(0x1000));
    put(0x304, u32(12));
    put(0x308, u16(0xa080));

    ImagePatch::Patch patch;
    patch.oldSize = patch.newSize = u32(program.size());
    ImagePatch::ParseImage(program, patch.after);
    patch.runs.push_back({0, 0, patch.newSize});
    patch.moves.push_back({0x1010, 8, 4});
    ImagePatch::Streams streams;
    ImagePatch::WriteControl(patch, streams);
    CMemoryWriter file;
    piece(file, program);
    for (const std::vector<std::uint8_t>& stream : streams)
        piece(file, stream);
    seeds.add(file);
}

FUZZ(content_state)
{
    const std::string path = fuzz::game_folder() + "state.txt";
    fuzz::write(path, bytes);
    ContentState::LoadCache(path);
}
SEEDS(content_state)
{
    seeds.add("schema=" + std::string(ContentManifest::SchemaState) + "\ncontent-id=" + hash + "\n" + hash + "\t100\t13300000000\ta.xdb0\n");
}
