// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Packs a gamedata tree into an .xdb0 archive. A release-time tool, never shipped to a player.
//
//   GrizzlyPack.exe <tree> <header.ltx> <out.xdb0> [.ext ...]
//
// The archive is three chunks: the header (the .ltx as it is), the files' bytes one after another, and the index the
// engine's LZ coder compresses. Files of the named extensions are compressed with LZO1X-999, every one on its own, which
// is the form CLocatorAPI::file_from_archive decompresses; the rest are stored. A file that would not shrink is stored
// too: the engine tells the two apart by the sizes alone. Every compressed file is decompressed with the engine's own
// routine and compared before it is written.
//
// One tree packs into the same bytes on every machine: the files go folder by folder in the order NTFS lists them (names
// compared upper-cased), and the index names the folders that hold no other folder before the files. This is also, byte for
// byte, what AXRToolset's converter wrote before this tool, so a stored bundle packed again is the published one.
//
// Exits non-zero on failure.

#include <windows.h>

#include "Common/Common.hpp"
#include "xrCore/xrCore.h"
#include "xrCore/LocatorAPI.h"
#include "xrCore/lzhuf.h"
#include "xrCore/Compression/rt_compressor.h"

#include "lzo/lzo1x.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace
{
constexpr u32 kHeaderChunk = 666;
constexpr u32 kDataChunk = 0;
constexpr u32 kIndexChunk = 1;

struct Entry
{
    fs::path path;
    std::wstring key; // what the order goes by: the relative path upper-cased, its separators below every character
    std::string name; // the relative path lower-cased, in Windows-1251; a folder's ends in a backslash
    bool folder{};
    u32 size{}, packed_size{}, crc{}, at{};
    std::vector<u8> packed; // empty: stored
};

[[noreturn]] void fail(const std::string& what) { throw std::runtime_error(what); }

std::wstring cased(std::wstring text, DWORD how)
{
    if (!text.empty())
        LCMapStringEx(LOCALE_NAME_INVARIANT, how, text.c_str(), int(text.size()), text.data(), int(text.size()), nullptr,
            nullptr, 0);
    return text;
}

std::wstring lower(std::wstring text) { return cased(std::move(text), LCMAP_LOWERCASE); }

std::vector<u8> read_file(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
        fail("cannot open " + path.string());
    const std::streamoff size = file.tellg();
    if (size < 0 || size > std::streamoff(0x7fffffff))
        fail("too large for an archive entry: " + path.string());
    std::vector<u8> data(static_cast<size_t>(size));
    file.seekg(0);
    if (size && !file.read(reinterpret_cast<char*>(data.data()), size))
        fail("cannot read " + path.string());
    return data;
}

// The engine opens an archive's files through Windows-1251: a name it lacks could never be asked for.
std::string archive_name(const std::wstring& relative)
{
    BOOL lost = FALSE;
    char name[512];
    const int length = WideCharToMultiByte(1251, WC_NO_BEST_FIT_CHARS, relative.c_str(), int(relative.size()), name,
        int(std::size(name)), nullptr, &lost);
    if (length <= 0 || lost)
        fail("a name the engine cannot read: " + fs::path(relative).string());
    return {name, size_t(length)};
}

std::vector<Entry> list_tree(const fs::path& root)
{
    std::vector<Entry> entries;
    for (const fs::directory_entry& item : fs::recursive_directory_iterator(root))
    {
        Entry entry;
        entry.path = item.path();
        entry.folder = item.is_directory();
        if (entry.folder && std::any_of(fs::directory_iterator(item.path()), fs::directory_iterator(),
                                [](const fs::directory_entry& inner) { return inner.is_directory(); }))
            continue;
        std::wstring relative = item.path().lexically_relative(root).wstring();
        entry.key = cased(relative, LCMAP_UPPERCASE);
        std::replace(entry.key.begin(), entry.key.end(), L'\\', L'\x1');
        if (entry.folder)
            relative += L'\\';
        entry.name = archive_name(lower(std::move(relative)));
        entries.push_back(std::move(entry));
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b)
        { return a.folder != b.folder ? a.folder : a.key < b.key; });
    return entries;
}

// The file's checksum and, where it is asked for and pays, its compressed bytes.
void pack(Entry& entry, bool compress, std::vector<u8>& work)
{
    const std::vector<u8> source = read_file(entry.path);
    entry.size = entry.packed_size = u32(source.size());
    entry.crc = crc32(source.data(), entry.size);
    if (!compress || source.empty())
        return;

    work.resize(LZO1X_999_MEM_COMPRESS);
    std::vector<u8> packed(source.size() + source.size() / 16 + 67);
    lzo_uint length = packed.size();
    if (lzo1x_999_compress(source.data(), source.size(), packed.data(), &length, work.data()) != LZO_E_OK)
        fail("LZO failed on " + entry.name);

    // Under a sixteenth saved is not worth the copy that a read of a compressed file makes.
    if (length > source.size() - source.size() / 16)
        return;

    std::vector<u8> check(source.size());
    lzo_uint optimized = check.size();
    if (lzo1x_optimize(packed.data(), length, check.data(), &optimized, nullptr) != LZO_E_OK ||
        rtc_decompress(check.data(), check.size(), packed.data(), length) != source.size() || check != source)
        fail("the engine does not read back " + entry.name);

    packed.resize(length);
    packed.shrink_to_fit();
    entry.packed_size = u32(length);
    entry.packed = std::move(packed);
}

void pack_all(std::vector<Entry>& entries, const std::vector<std::wstring>& extensions)
{
    std::atomic<size_t> next{};
    std::atomic<bool> failed{};
    std::string error;
    std::mutex error_lock;
    std::vector<std::thread> workers;
    for (u32 i = 0; i < std::max(1u, std::thread::hardware_concurrency()); ++i)
        workers.emplace_back([&]
        {
            std::vector<u8> work;
            for (size_t at; !failed && (at = next++) < entries.size();)
            {
                Entry& entry = entries[at];
                if (entry.folder)
                    continue;
                try
                {
                    const std::wstring extension = lower(entry.path.extension().wstring());
                    pack(entry, std::find(extensions.begin(), extensions.end(), extension) != extensions.end(), work);
                }
                catch (const std::exception& e)
                {
                    std::lock_guard lock(error_lock);
                    error = e.what();
                    failed = true;
                }
            }
        });
    for (std::thread& worker : workers)
        worker.join();
    if (failed)
        fail(error);
}

struct Output
{
    std::ofstream file;

    void write(const void* data, size_t size)
    {
        if (size && !file.write(static_cast<const char*>(data), std::streamsize(size)))
            fail("cannot write the archive");
    }
    void chunk(u32 id, size_t size)
    {
        const u32 head[2]{id, u32(size)};
        write(head, sizeof head);
    }
};

void write_archive(const fs::path& out, const std::vector<u8>& header, std::vector<Entry>& entries)
{
    // A chunk's size and an entry's place are 32 bits wide.
    u64 at = sizeof(u32) * 2 + header.size() + sizeof(u32) * 2;
    const u64 data_at = at;
    for (Entry& entry : entries)
        if (!entry.folder)
        {
            entry.at = u32(at);
            at += entry.packed_size;
            if (at > 0xffffffffull)
                fail("the archive is over 4 GB");
        }

    CMemoryWriter index;
    for (const Entry& entry : entries)
        CLocatorAPI::archive_file_header(index, entry.name.c_str(), entry.size, entry.packed_size, entry.crc, entry.at);
    u8* index_data{};
    size_t index_size{};
    _compressLZ(&index_data, &index_size, index.pointer(), index.size());

    Output output{std::ofstream(out, std::ios::binary | std::ios::trunc)};
    if (!output.file)
        fail("cannot create " + out.string());
    output.chunk(kHeaderChunk, header.size());
    output.write(header.data(), header.size());
    output.chunk(kDataChunk, size_t(at - data_at));
    for (const Entry& entry : entries)
    {
        if (entry.folder)
            continue;
        if (!entry.packed.empty())
        {
            output.write(entry.packed.data(), entry.packed.size());
            continue;
        }
        const std::vector<u8> source = read_file(entry.path);
        if (source.size() != entry.size || crc32(source.data(), entry.size) != entry.crc)
            fail("changed while it was packed: " + entry.name);
        output.write(source.data(), source.size());
    }
    output.chunk(kIndexChunk | u32(CFS_CompressMark), index_size);
    output.write(index_data, index_size);
    output.file.close();
    if (!output.file)
        fail("cannot write the archive");
}
}

int wmain(int argc, wchar_t** argv)
{
    if (argc < 4)
    {
        std::fputs("usage: GrizzlyPack <tree> <header.ltx> <out.xdb0> [.ext ...]\n", stderr);
        return 2;
    }
    const fs::path out = argv[3];
    try
    {
        if (lzo_init() != LZO_E_OK)
            fail("LZO did not start");
        std::vector<std::wstring> extensions;
        for (int i = 4; i < argc; ++i)
            extensions.push_back(lower(argv[i]));

        const std::vector<u8> header = read_file(argv[2]);
        std::vector<Entry> entries = list_tree(argv[1]);
        pack_all(entries, extensions);
        write_archive(out, header, entries);

        u64 size{}, packed{}, files{}, compressed{};
        for (const Entry& entry : entries)
        {
            files += !entry.folder;
            compressed += !entry.packed.empty();
            size += entry.size;
            packed += entry.packed_size;
        }
        if (!files)
            fail("the tree holds no file");
        std::printf("%llu files, %llu compressed, %llu -> %llu bytes\n", files, compressed, size, packed);
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "GrizzlyPack: %s\n", e.what());
        std::error_code ignored;
        fs::remove(out, ignored);
        return 1;
    }
}
