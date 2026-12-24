// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The release-time side of the updates, never shipped to a player: what has to be cut, compared
// and read exactly the way the clients do it. tools\package\update_pack.py packs what it makes.
//
//   GrizzlyDelta.exe --chunk-map <file> <out.chunks>
//       The file's content-defined chunks - length and hash, nothing else (ContentChunks.h).
//
//   GrizzlyDelta.exe --image-patch <old program> <new program> <out>
//       The streams of a patch between two builds of a program (ImagePatch.h): a u32 length per
//       stream, then the streams, unpacked. Exit code 5: not worth or not able to be patched so.
//
//   GrizzlyDelta.exe --check-pack <pack> [folder]...
//       Makes every file the pack's own records make, with the clients' code, out of the files
//       found under the folders, and compares its hash.
//
//   GrizzlyDelta.exe --update <base url> <version> <installed version> <game folder> <cache folder> <out.zip>
//       Takes an update the way the game does: <base url>/<version>/<asset>. The sizes and digests
//       GitHub would say come from <base url>/<version>/assets.txt, a line "<sha256> <size> <name>" each.
//
//   GrizzlyDelta.exe --module <base url> <tag> <installed module> <cache folder> <payload folder>
//       Lays down a module's release the way the game does: its index is the .files of assets.txt, its
//       packages the .zip the index names, its pack the .pack.
//
// Exits non-zero on failure.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>

#include "ImageDiff.h"
#include "xrContentSync/ContentChunks.h"
#include "xrContentSync/ContentHash.h"
#include "xrContentSync/EngineUpdate.h"
#include "xrContentSync/ModuleUpdate.h"

#pragma comment(lib, "bcrypt.lib")

namespace
{
struct Mapping
{
    HANDLE file{INVALID_HANDLE_VALUE};
    HANDLE mapping{};
    const unsigned char* data{};
    std::uint64_t size{};

    ~Mapping()
    {
        if (data)
            UnmapViewOfFile(data);
        if (mapping)
            CloseHandle(mapping);
        if (file != INVALID_HANDLE_VALUE)
            CloseHandle(file);
    }

    bool Open(const std::wstring& path)
    {
        file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        LARGE_INTEGER length{};
        if (!GetFileSizeEx(file, &length) || !length.QuadPart)
            return false;
        size = static_cast<std::uint64_t>(length.QuadPart);
        mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!mapping)
            return false;
        data = static_cast<const unsigned char*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
        return data != nullptr;
    }
};

bool sha256(const void* data, std::uint64_t size, std::string& hex)
{
    BCRYPT_ALG_HANDLE algorithm{};
    BCRYPT_HASH_HANDLE hash{};
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        return false;
    bool ok = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0;
    // BCryptHashData takes a ULONG, and a bundle may be several gigabytes.
    for (std::uint64_t offset = 0; ok && offset < size;)
    {
        const ULONG piece = static_cast<ULONG>(std::min<std::uint64_t>(size - offset, 1u << 30));
        ok = BCryptHashData(hash, static_cast<PUCHAR>(const_cast<void*>(data)) + offset, piece, 0) >= 0;
        offset += piece;
    }
    unsigned char digest[32]{};
    ok = ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0;
    if (hash)
        BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);

    static constexpr char digits[] = "0123456789abcdef";
    hex.clear();
    for (const unsigned char byte : digest)
    {
        hex.push_back(digits[byte >> 4]);
        hex.push_back(digits[byte & 0x0f]);
    }
    return ok;
}

int image_patch(wchar_t** argv)
{
    Mapping before;
    Mapping after;
    if (!before.Open(argv[0]) || !after.Open(argv[1]))
    {
        std::fwprintf(stderr, L"could not read the programs\n");
        return 3;
    }
    ImagePatch::Streams streams;
    std::string error;
    if (!ImageDiff::Make({before.data, static_cast<std::size_t>(before.size)}, {after.data, static_cast<std::size_t>(after.size)},
            streams, error))
    {
        std::fwprintf(stderr, L"no patch: %hs\n", error.c_str());
        return 5;
    }
    std::ofstream out(argv[2], std::ios::binary | std::ios::trunc);
    for (const std::vector<std::uint8_t>& stream : streams)
    {
        const std::uint32_t size = static_cast<std::uint32_t>(stream.size());
        out.write(reinterpret_cast<const char*>(&size), sizeof(size));
    }
    for (const std::vector<std::uint8_t>& stream : streams)
        out.write(reinterpret_cast<const char*>(stream.data()), static_cast<std::streamsize>(stream.size()));
    out.close();
    return out.fail() ? 6 : 0;
}

bool read_file(const std::filesystem::path& path, std::vector<std::uint8_t>& bytes)
{
    Mapping file;
    if (!file.Open(path.wstring()))
        return false;
    bytes.assign(file.data, file.data + file.size);
    return true;
}

std::string hex_of(std::span<const std::uint8_t> bytes)
{
    std::string text;
    for (const std::uint8_t byte : bytes)
        (text += "0123456789abcdef"[byte >> 4]) += "0123456789abcdef"[byte & 15];
    return text;
}

int check_pack(int count, wchar_t** argv)
{
    std::map<std::string, std::filesystem::path> files;
    const std::atomic_bool never{};
    for (int index = 1; index != count; ++index)
        for (const auto& entry : std::filesystem::recursive_directory_iterator(argv[index]))
            if (entry.is_regular_file())
                files.emplace(ContentHash::File(entry.path().wstring(), never), entry.path());

    Mapping pack;
    UpdatePack::Index index;
    std::string error = "the head is damaged";
    std::uint32_t packed = 0;
    std::uint32_t unpacked = 0;
    if (!pack.Open(argv[0]) || pack.size < UpdatePack::HeadBytes ||
        !UpdatePack::ParseHead({pack.data, UpdatePack::HeadBytes}, packed, unpacked) || packed > pack.size - UpdatePack::HeadBytes ||
        !UpdatePack::ParseIndex({pack.data + UpdatePack::HeadBytes, packed}, unpacked, pack.size, index, error))
    {
        std::fwprintf(stderr, L"the pack cannot be read: %hs\n", error.c_str());
        return 4;
    }

    std::size_t checked = 0;
    for (const UpdatePack::Record& record : index.records)
    {
        if (record.source)
            continue;
        const UpdatePack::Bytes data(pack.data + record.offset, static_cast<std::size_t>(record.packed));
        std::vector<std::uint8_t> made;
        bool ok = false;
        error.clear();
        if (record.way == UpdatePack::Way::Chunks)
        {
            // Each frame against the key of its chunk; the whole against the file's hash.
            UpdatePack::Chunks chunks;
            ContentHash::Stream digest;
            ok = digest.Open() && UpdatePack::ParseChunks(record, data, pack.size, chunks, error);
            for (std::size_t chunk = 0; ok && chunk != chunks.map.chunks.size(); ++chunk)
            {
                made.resize(chunks.map.chunks[chunk].length);
                ok = UpdatePack::Unpack({pack.data + chunks.places[chunk],
                         static_cast<std::size_t>(chunks.places[chunk + 1] - chunks.places[chunk])}, made) &&
                    ContentHash::Buffer(made.data(), made.size()).starts_with(hex_of(chunks.map.chunks[chunk].key)) &&
                    digest.Append(made.data(), made.size());
            }
            ok = ok && digest.Finish() == record.target;
        }
        else
        {
            std::vector<std::uint8_t> base;
            const auto from = files.find(record.from);
            if (!record.from.empty() && (from == files.end() || !read_file(from->second, base)))
            {
                std::fwprintf(stderr, L"%hs: the file it starts from is not under the folders\n", record.from.c_str());
                return 4;
            }
            ok = UpdatePack::Make(record, data, base, made, error) && ContentHash::Buffer(made.data(), made.size()) == record.target;
        }
        if (!ok)
        {
            std::fwprintf(stderr, L"%hs does not come out: %hs\n", record.target.c_str(), error.c_str());
            return 4;
        }
        ++checked;
    }
    std::wprintf(L"%zu record(s) checked\n", checked);
    return 0;
}

bool fetch_text(const std::wstring& url, std::string& text)
{
    HttpClient::Session session;
    HttpClient::Request request;
    std::string error;
    char buffer[4096];
    std::uint32_t read = 0;
    if (!request.Send(session, url, 0, 0, error) || request.Status() != 200)
        return false;
    while (request.Read(buffer, sizeof(buffer), read) && read)
        text.append(buffer, read);
    return true;
}

// The assets of a release, or none with a word about it.
std::vector<UpdateFiles::Asset> published(const UpdateFiles::Elsewhere& address, const std::string& tag)
{
    std::string list;
    std::vector<UpdateFiles::Asset> assets;
    if (!fetch_text(address(tag, "assets.txt"), list))
        std::fwprintf(stderr, L"no list of assets\n");
    std::istringstream lines(list);
    for (UpdateFiles::Asset asset; lines >> asset.sha256 >> asset.size >> asset.name;)
    {
        asset.url = address(tag, asset.name);
        assets.push_back(asset);
    }
    return assets;
}

UpdateFiles::Elsewhere releases_of(std::string base)
{
    return [base = std::move(base)](const std::string& tag, const std::string& asset)
    { return HttpClient::Widen(base + "/" + tag + "/" + asset); };
}

int update(wchar_t** argv)
{
    const std::atomic_bool never{};
    const std::string version = HttpClient::Narrow(argv[1]);
    std::string error;
    EngineUpdate::Release release{.version = version, .elsewhere = releases_of(HttpClient::Narrow(argv[0]))};
    for (const EngineUpdate::Asset& asset : published(release.elsewhere, version))
    {
        if (asset.name.ends_with("-Update.zip"))
            release.archive = asset;
        else if (asset.name.ends_with("-Update.pack"))
            release.pack = asset;
    }
    if (release.archive.name.empty())
        return 3;

    std::atomic<std::uint64_t> fetched{};
    std::atomic<std::uint64_t> total{};
    EngineUpdate work(release, argv[3], argv[4]);
    if (!work.Prepare(never, error))
    {
        std::wprintf(L"whole archive: %hs\n", error.c_str());
        if (!work.FetchWhole(argv[5], fetched, never, error))
        {
            std::fwprintf(stderr, L"failed: %hs\n", error.c_str());
            return 6;
        }
        std::wprintf(L"fetched %llu\n", fetched.load());
        return 0;
    }
    std::wprintf(L"%zu of %zu file(s) differ, %llu byte(s) to fetch\n%hs\n", work.Differing(), work.Declared(),
        work.DownloadBytes(), work.Describe().c_str());
    std::string digest;
    if (work.Build(HttpClient::Narrow(argv[2]), argv[5], digest, {fetched, total}, never, error) != EngineUpdate::Result::Done)
    {
        std::fwprintf(stderr, L"failed after %llu: %hs\n", fetched.load(), error.c_str());
        return 6;
    }
    std::wprintf(L"fetched %llu, archive %hs\n", fetched.load(), digest.c_str());
    return 0;
}

int module(wchar_t** argv)
{
    const std::atomic_bool never{};
    ModuleUpdate::Release release{.elsewhere = releases_of(HttpClient::Narrow(argv[0]))};
    std::map<std::string, UpdateFiles::Asset> assets;
    std::string index;
    for (const UpdateFiles::Asset& asset : published(release.elsewhere, HttpClient::Narrow(argv[1])))
    {
        assets[asset.name] = asset;
        if (asset.name.ends_with(".pack"))
            release.pack = asset;
        else if (asset.name.ends_with(".files") && !fetch_text(asset.url, index))
            return 3;
    }
    std::istringstream lines(index);
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream words(line);
        std::string word;
        words >> word;
        if (word == "pack")
        {
            words >> word;
            release.packages.push_back(assets.at(word));
        }
        else if (word == "file")
        {
            ModuleUpdate::File file;
            std::uint64_t packed = 0;
            unsigned method = 0;
            words >> file.sha256 >> file.size >> file.package >> file.record.begin >> packed >> method >> std::ws;
            std::getline(words, file.path);
            --file.package;
            file.record.end = file.record.begin + packed;
            file.deflated = method != 0;
            release.files.push_back(std::move(file));
        }
    }

    std::atomic<std::uint64_t> done{};
    std::atomic<std::uint64_t> total{};
    std::string error;
    std::filesystem::create_directories(argv[4]);
    const std::uint64_t offered = ModuleUpdate(release, argv[2], {}, argv[3]).Estimate(never);
    ModuleUpdate work(std::move(release), argv[2], argv[4], argv[3]);
    if (!work.Prepare({done, total}, never, error))
    {
        std::fwprintf(stderr, L"failed: %hs\n", error.c_str());
        return 6;
    }
    std::wprintf(L"offered as %llu\n%zu file(s) reused, %llu byte(s) to fetch\n%hs\n", offered, work.Reused(), work.DownloadBytes(), work.Describe().c_str());
    done = 0;
    total = work.DownloadBytes();
    if (!work.Build({done, total}, never, error))
    {
        std::fwprintf(stderr, L"failed after %llu: %hs\n", done.load(), error.c_str());
        return 6;
    }
    std::wprintf(L"fetched %llu of %llu\n", done.load(), total.load());
    return 0;
}
}

int wmain(int argc, wchar_t** argv)
{
    const std::wstring_view mode = argc > 1 ? argv[1] : L"";
    if (mode == L"--image-patch" && argc == 5)
        return image_patch(argv + 2);
    if (mode == L"--check-pack" && argc > 2)
        return check_pack(argc - 2, argv + 2);
    if (mode == L"--update" && argc == 8)
        return update(argv + 2);
    if (mode == L"--module" && argc == 7)
        return module(argv + 2);
    if (mode != L"--chunk-map" || argc != 4)
    {
        std::fwprintf(stderr, L"usage: GrizzlyDelta --chunk-map | --image-patch | --check-pack | --update | --module (see GrizzlyDelta.cpp)\n");
        return 2;
    }

    Mapping bundle;
    if (!bundle.Open(argv[2]))
    {
        std::fwprintf(stderr, L"could not read the file: %s\n", argv[2]);
        return 3;
    }

    ContentChunks::Map map;
    map.targetSize = bundle.size;
    if (!sha256(bundle.data, bundle.size, map.targetHash))
    {
        std::fwprintf(stderr, L"could not hash the bundle\n");
        return 4;
    }

    std::string error;
    if (!ContentChunks::ChunkBuffer(bundle.data, bundle.size, map.chunks, error) ||
        !ContentChunks::WriteMap(argv[3], map, error))
    {
        std::fwprintf(stderr, L"could not write the chunk map: %hs\n", error.c_str());
        return 6;
    }
    std::wprintf(L"%llu %llu\n", static_cast<unsigned long long>(map.chunks.size()),
        static_cast<unsigned long long>(bundle.size));
    return 0;
}
