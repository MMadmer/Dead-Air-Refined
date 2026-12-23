// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"
#include "xrCore/FS_internal.h"
#include "xrCore/Compression/rt_compressor.h"

#include "check.h"

#include <filesystem>
#include <format>
#include <fstream>
#include <vector>

namespace
{
// The engine's file system over a folder of this run alone; both are gone with the test.
struct Disk
{
    std::string root;

    Disk()
    {
        root = std::format("{}grizzly_files_{}", std::filesystem::temp_directory_path().string(), GetCurrentProcessId());
        xr_strlwr(root.data()); // names are kept in low case, and a list or a length is asked for by the name kept
        std::filesystem::create_directories(root);
        const std::string config = root + "\\fsgame.ltx";
        std::ofstream(config, std::ios::binary) << "$app_data_root$ = false| false| $fs_root$| appdata\\\r\n"
                                                   "$logs$ = false| false| $app_data_root$| logs\\\r\n"
                                                   "$game_data$ = true| false| $fs_root$| gamedata\\\r\n";
        FS._initialize(config.c_str());
    }
    ~Disk()
    {
        FS._destroy();
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
};

struct Packed
{
    std::string name;
    std::string text;
    bool compressed;
};

void write_file(const std::string& path, const void* data, const size_t size)
{
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream(path, std::ios::binary).write(static_cast<const char*>(data), size);
}

// An archive as the packer writes one: a header with the entry point, the files' bytes, the packed index.
void write_archive(const std::string& path, const std::string& entry_point, const std::vector<Packed>& files)
{
    CMemoryWriter archive, index;
    const std::string header = "[header]\r\nauto_load = true\r\nentry_point = $fs_root$\\" + entry_point + "\r\n";
    archive.w_chunk(CFS_HeaderChunkID, const_cast<char*>(header.data()), header.size());
    archive.open_chunk(0);
    for (const Packed& file : files)
    {
        const u32 at = u32(archive.tell()), size = u32(file.text.size());
        std::vector<u8> bytes(file.text.begin(), file.text.end());
        if (file.compressed)
        {
            bytes.resize(rtc_csize(size));
            bytes.resize(rtc_compress(bytes.data(), bytes.size(), file.text.data(), size));
        }
        archive.w(bytes.data(), bytes.size());
        CLocatorAPI::archive_file_header(index, file.name.c_str(), size, u32(bytes.size()), crc32(file.text.data(), size), at);
    }
    archive.close_chunk();
    archive.w_chunk(1 | CFS_CompressMark, index.pointer(), index.size());
    write_file(path, archive.pointer(), archive.size());
}

std::string read_all(pcstr path)
{
    IReader* reader = FS.r_open(path);
    if (!reader)
        return "<none>";
    std::string text(static_cast<const char*>(reader->pointer()), reader->length());
    FS.r_close(reader);
    return text;
}
} // namespace

TEST(files, archives_and_loose_files_are_found_as_released)
{
    const Disk disk;
    const std::string root = disk.root + "\\packs\\";
    std::string long_text;
    for (int i = 0; i < 3000; ++i)
        long_text += std::format("line {}\r\n", i % 50);
    write_archive(root + "one.xdb0", "packed\\", {{"configs\\a.ltx", "from one", false}, {"configs\\deep\\b.ltx", long_text, true}, {"c.txt", "c", false}});
    write_archive(root + "two.xdb0", "packed\\", {{"configs\\a.ltx", "from two", false}});
    write_file(root + "loose\\Mixed.Case.txt", "loose", 5);
    write_file(root + "loose\\big.bin", long_text.data(), long_text.size());
    FS.append_path("$packs$", root.c_str(), nullptr, true);

    const std::string base = disk.root + "\\packed\\";
    CHECK(read_all((base + "configs\\a.ltx").c_str()) == "from two");
    CHECK(read_all((base + "CONFIGS\\Deep\\B.ltx").c_str()) == long_text);
    CHECK(read_all((base + "c.txt").c_str()) == "c");
    CHECK(read_all((base + "absent.txt").c_str()) == "<none>");
    CHECK(read_all((root + "loose\\mixed.case.txt").c_str()) == "loose");
    CHECK(read_all((root + "loose\\big.bin").c_str()) == long_text);
    CHECK(FS.file_length((base + "configs\\deep\\b.ltx").c_str()) == int(long_text.size()));

    std::string text;
    FS_FileSet found;
    FS.file_list(found, base.c_str(), FS_ListFiles | FS_ListFolders);
    for (const FS_File& file : found)
        text += std::format("{} {}\n", file.name, file.size);
    found.clear();
    FS.file_list(found, (base + "configs\\").c_str(), FS_ListFiles | FS_RootOnly, "*.ltx");
    for (const FS_File& file : found)
        text += std::format("{}\n", file.name);
    tests::golden("files/list.txt", text);
}
