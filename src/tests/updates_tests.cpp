// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// What an update is made of: the bytes of a release kept between two starts of the game, the pack that says the cheapest way to a
// file, the patch between two builds of a program, and the journal that makes an update one step.

#include "net_server.h"

#include "xrContentSync/ContentCommit.h"
#include "xrContentSync/ContentManifest.h"
#include "xrContentSync/ContentPaths.h"
#include "xrContentSync/ContentResolver.h"
#include "xrContentSync/ImagePatch.h"
#include "xrContentSync/ModuleUpdate.h"
#include "xrContentSync/RangeStore.h"
#include "xrContentSync/UpdateApply.h"
#include "xrContentSync/UpdateArchive.h"
#include "xrContentSync/UpdateFiles.h"
#include "xrContentSync/UpdateJournal.h"
#include "xrContentSync/UpdatePack.h"
#include "xrNet/Hash.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>

using tests::Server;
using tests::client_of;

namespace
{
const std::string kUrl = "https://example.com/v1/asset";
const std::string kSigned = "https://storage.example.com/signed";

std::string made_bytes(std::size_t size, unsigned seed = 7)
{
    tests::Random random{seed};
    std::string bytes(size, '\0');
    for (char& byte : bytes)
        byte = static_cast<char>(random.below(256));
    return bytes;
}

UpdatePack::Bytes bytes_of(std::string_view text) { return {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}; }
std::string text_of(std::span<const std::uint8_t> bytes) { return {bytes.begin(), bytes.end()}; }

template <class T>
std::string little_endian(T value)
{
    std::string bytes;
    for (std::size_t index = 0; index != sizeof(T); ++index)
        bytes += static_cast<char>(value >> index * 8 & 0xff);
    return bytes;
}

std::string content_of(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

bool put(const std::filesystem::path& path, std::string_view text)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(file.flush());
}

// A store of one asset, opened as often as a game that is started again opens it.
struct Kept
{
    std::filesystem::path folder;
    Server server;
    std::uint64_t size{};
    std::optional<RangeStore> store{};

    Kept(const char* name, std::string asset, bool known = true)
        : folder(tests::scratch_path() / "updates" / name), server{std::move(asset), {{}}}, size(known ? server.asset.size() : 0)
    {
        reopen();
    }

    void reopen()
    {
        store.reset();
        store.emplace(folder, "key", kUrl, size);
    }

    Net::Outcome fetch(ByteRange range)
    {
        Net::Client client = client_of(server);
        std::string error;
        return store->Fetch(client, range, nullptr, {}, error);
    }

    // Whether the range is here and holds what the asset holds there.
    bool holds(ByteRange range) const
    {
        std::vector<std::uint8_t> bytes;
        return store->Read(range, bytes) && text_of(bytes) == server.asset.substr(range.begin, range.end - range.begin);
    }

    // The bytes the requests from this one on asked for.
    std::uint64_t asked(std::size_t from) const
    {
        std::uint64_t bytes = 0;
        for (; from != server.requests.size(); ++from)
        {
            const std::string& range = server.requests[from].headers.front().value; // bytes=<begin>-<last>
            bytes += std::stoull(range.substr(range.find('-') + 1)) - std::stoull(range.substr(6)) + 1;
        }
        return bytes;
    }
};

const std::string kFirst(64, 'a');
const std::string kSecond(64, 'b');
const std::string kThird(64, 'c');

bool read_index(std::string_view text, std::uint64_t packSize, UpdatePack::Index& index)
{
    std::string error;
    const bool read = UpdatePack::ParseIndex(bytes_of(text), static_cast<std::uint32_t>(text.size()), packSize, index, error);
    CHECK(read == error.empty(), "%s", error.c_str());
    return read;
}

// A Zstandard frame of `size` bytes of one letter, 255 at most: ten bytes, whatever the size.
std::string frame_of(char letter, std::uint8_t size)
{
    constexpr std::uint32_t lastOfOneByte = 1 | 1 << 1;
    std::string frame = little_endian(0xfd2fb528u) + '\x20' + static_cast<char>(size);
    frame += little_endian(std::uint32_t{size} << 3 | lastOfOneByte).substr(0, 3);
    return frame + letter;
}

// A pack of nothing but a chunk table and the frames behind it.
struct ChunkPack
{
    std::vector<std::string> chunks;
    std::string target;
    std::string table;
    std::string bytes;
    UpdatePack::Record record;
};

ChunkPack chunk_pack()
{
    ChunkPack pack{{made_bytes(40, 1), std::string(200, 'x'), made_bytes(5, 2), std::string(90, 'y')}};
    std::string frames;
    for (std::size_t index = 0; index != pack.chunks.size(); ++index)
    {
        const std::string& chunk = pack.chunks[index];
        const std::string frame = index % 2 ? frame_of(chunk.front(), static_cast<std::uint8_t>(chunk.size())) : chunk;
        pack.table += little_endian(static_cast<std::uint32_t>(chunk.size())) + little_endian(static_cast<std::uint32_t>(frame.size())) +
            std::string(ContentChunks::KeyBytes, 'k');
        pack.target += chunk;
        frames += frame;
    }
    const std::string before = "something else";
    pack.bytes = before + pack.table + frames;
    pack.record = {.way = UpdatePack::Way::Chunks, .offset = before.size(), .packed = pack.table.size(),
        .count = static_cast<std::uint32_t>(pack.chunks.size()), .target = kFirst, .size = pack.target.size()};
    return pack;
}

constexpr std::uint32_t kCode = 0x200;       // where the section of the program lies in the file
constexpr std::uint32_t kCodeAddress = 0x1000;
constexpr std::uint32_t kCodeSize = 0x200;

// A program of two functions and a number; `gap` bytes were added at the end of the first function.
std::vector<std::uint8_t> program_of(std::uint32_t gap, std::uint32_t relocations = 0)
{
    std::vector<std::uint8_t> file(kCode + kCodeSize);
    const auto at = [&file](std::size_t place, auto value) { std::memcpy(file.data() + place, &value, sizeof(value)); };
    constexpr std::size_t header = 0x40;
    constexpr std::size_t optional = header + 24;
    constexpr std::size_t section = optional + 240;
    at(0, std::uint16_t{0x5a4d});
    at(0x3c, static_cast<std::uint32_t>(header));
    at(header, std::uint32_t{0x4550});
    at(header + 4, std::uint16_t{0x8664});
    at(header + 6, std::uint16_t{1});
    at(header + 20, std::uint16_t{240});
    at(optional, std::uint16_t{0x20b});
    at(optional + 24, std::uint64_t{0x140000000});
    at(optional + 108, std::uint32_t{16});
    at(optional + 112 + 5 * 8, relocations ? kCodeAddress + 0x100 : 0u);
    at(optional + 116 + 5 * 8, relocations);
    at(section + 8, kCodeSize);
    at(section + 12, kCodeAddress);
    at(section + 16, kCodeSize);
    at(section + 20, kCode);
    at(section + 36, std::uint32_t{0x20000000}); // code

    std::fill(file.begin() + kCode, file.end(), std::uint8_t{0xcc});
    const std::uint32_t second = 0x80 + gap;
    const std::uint32_t number = 0x180 + gap;
    at(kCode, std::uint8_t{0xe8}); // call second
    at(kCode + 1, second - 5);
    at(kCode + 5, std::uint8_t{0xc3});
    std::fill_n(file.begin() + kCode + 6, gap, std::uint8_t{0x90});
    const std::uint8_t address[] = {0x48, 0x8d, 0x05}; // lea rax, [number]
    std::ranges::copy(address, file.begin() + kCode + second);
    at(kCode + second + 3, number - (second + 7));
    at(kCode + second + 7, std::uint8_t{0xc3});
    at(kCode + number, std::uint32_t{0x11223344});
    return file;
}

struct ProgramPatch
{
    std::vector<std::uint8_t> before = program_of(0);
    std::vector<std::uint8_t> after = program_of(16);
    ImagePatch::Streams streams;

    ProgramPatch()
    {
        ImagePatch::Patch patch;
        patch.oldSize = static_cast<std::uint32_t>(before.size());
        patch.newSize = static_cast<std::uint32_t>(after.size());
        CHECK(ImagePatch::ParseImage(after, patch.after));
        patch.runs = {{0, 0, kCode}, {kCode, kCode, 6}, {kCode + 6 + 16, kCode + 6, kCodeSize - 6 - 16}};
        ImagePatch::WriteControl(patch, streams);
        streams[ImagePatch::StreamExtra].assign(16, 0x90);
    }

    bool apply(std::vector<std::uint8_t>& output) const
    {
        std::string error;
        const bool applied = ImagePatch::Apply(before, streams, output, error);
        CHECK(applied == error.empty(), "%s", error.c_str());
        return applied;
    }
};
} // namespace

TEST(updates, ranges_close_to_each_other_are_one_request)
{
    const std::vector<ByteRange> merged = MergeRanges({{10, 20}, {0, 5}, {40, 40}, {22, 30}, {12, 15}}, 2);
    CHECK(merged.size() == 2 && !merged[0].begin && merged[0].end == 5 && merged[1].begin == 10 && merged[1].end == 30);
}

// Against a map of the bytes that are here: fetched, given back, read, and opened anew in any order.
TEST(updates, a_byte_is_asked_for_once)
{
    Kept kept("once", made_bytes(3000));
    std::vector<bool> here(kept.server.asset.size());
    tests::Random random;
    for (unsigned step = 0; step != 400; ++step)
    {
        const std::uint64_t begin = random.below(2990);
        const ByteRange range{begin, std::min<std::uint64_t>(3000, begin + 1 + random.below(200))};
        const auto first = here.begin() + static_cast<std::ptrdiff_t>(range.begin);
        const auto last = here.begin() + static_cast<std::ptrdiff_t>(range.end);
        const auto missing = static_cast<std::uint64_t>(std::count(first, last, false));
        CHECK(kept.store->Missing(range) == missing, "step %u", step);
        CHECK(kept.holds(range) == !missing, "step %u", step);

        const unsigned what = random.below(8);
        if (what < 5)
        {
            const std::size_t asked = kept.server.requests.size();
            CHECK(kept.fetch(range) == Net::Outcome::Done && kept.asked(asked) == missing && kept.holds(range), "step %u", step);
            std::fill(first, last, true);
        }
        else if (what < 7)
        {
            kept.store->Forget(range);
            std::fill(first, last, false);
        }
        else
            kept.reopen();
    }
}

TEST(updates, a_dropped_connection_leaves_what_came)
{
    Kept kept("dropped", made_bytes(500));
    kept.server.turns = {{.breaks = 70}, {.status = 0}};
    CHECK(kept.fetch({100, 300}) == Net::Outcome::Failed);
    kept.reopen();
    CHECK(kept.holds({100, 170}) && kept.store->Missing({100, 300}) == 130);
}

// The last line of the list was being written when the power went: what is left of it names fewer bytes than there are.
TEST(updates, a_line_that_was_cut_says_nothing)
{
    Kept kept("cut", made_bytes(1000));
    kept.fetch({0, 100});
    kept.fetch({200, 300});
    const std::filesystem::path list = kept.folder / "key.ranges";
    const std::string lines = content_of(list);
    CHECK(lines.starts_with("size 1000\n0 100 0\n") && lines.size() > 80, "%s", lines.c_str());
    for (std::size_t cut = 1; cut != 50; ++cut)
    {
        kept.store.reset();
        put(list, lines.substr(0, lines.size() - cut));
        kept.reopen();
        CHECK(kept.holds({0, 100}) && kept.store->Missing({299, 300}) == 1, "%zu", cut);
        for (std::uint64_t at = 200; at != 300; ++at)
            CHECK(kept.store->Missing({at, at + 1}) == 1 || kept.holds({at, at + 1}), "%zu", cut);
    }
    kept.fetch({200, 300});
    kept.reopen();
    CHECK(kept.holds({0, 100}) && kept.holds({200, 300}));
}

TEST(updates, a_list_that_says_more_than_there_is_is_not_believed)
{
    Kept kept("false", made_bytes(100));
    kept.store.reset();
    put(kept.folder / "key.data", kept.server.asset.substr(0, 10));
    put(kept.folder / "key.ranges", "size 100\n0 10 0\n95 10 0\n50 5 8\n20 0 0\n30 x 0\n18446744073709551615 9 0\n");
    kept.reopen();
    CHECK(kept.holds({0, 10}) && kept.store->Missing({0, 100}) == 90);
}

TEST(updates, a_length_that_was_not_known_is_kept)
{
    Kept kept("length", made_bytes(300), false);
    CHECK(kept.fetch({0, 1000}) == Net::Outcome::Done && kept.store->Size() == 300);
    kept.reopen();
    CHECK(kept.store->Size() == 300 && kept.holds({0, 300}));
    CHECK(kept.fetch({0, 1000}) == Net::Outcome::Done && kept.server.requests.size() == 1);
}

TEST(updates, a_redirect_is_followed_once)
{
    Kept kept("redirect", made_bytes(300));
    kept.server.turns = {{.url = kSigned}, {}, {.status = 403}, {.url = kSigned + "2"}, {}};
    for (std::uint64_t begin = 0; begin != 200; begin += 50)
        CHECK(kept.fetch({begin, begin + 10}) == Net::Outcome::Done && kept.holds({begin, begin + 10}));
    std::vector<std::string> asked;
    for (const Net::Request& request : kept.server.requests)
        asked.push_back(request.url);
    CHECK(asked == std::vector<std::string>({kUrl, kSigned, kSigned, kUrl, kSigned + "2"}));
}

TEST(updates, a_server_without_ranges_fills_the_whole_store)
{
    Kept kept("whole", made_bytes(300));
    kept.fetch({20, 30});
    kept.server.turns = {{.status = 200}};
    CHECK(kept.fetch({50, 60}) == Net::Outcome::NoRanges);
    CHECK(kept.fetch({0, 300}) == Net::Outcome::Done && kept.holds({0, 300}));
}

TEST(updates, a_cache_that_cannot_be_written_holds_nothing)
{
    put(tests::scratch_path() / "updates" / "file", "a file in the place of the folder");
    Kept kept("file", made_bytes(300));
    CHECK(kept.fetch({0, 100}) == Net::Outcome::Rejected && kept.store->Missing({0, 100}) == 100);
}

TEST(updates, a_removed_store_begins_anew)
{
    Kept kept("removed", made_bytes(300));
    kept.fetch({0, 100});
    kept.store->Remove();
    CHECK(kept.store->Missing({0, 100}) == 100 && std::filesystem::is_empty(kept.folder));
    CHECK(kept.fetch({50, 150}) == Net::Outcome::Done);
    kept.reopen();
    CHECK(kept.holds({50, 150}) && kept.store->Missing({0, 50}) == 50);
}

TEST(updates, a_record_is_its_size_and_its_hash)
{
    const std::string content = "what the archive holds";
    const auto length = static_cast<std::uint16_t>(content.size());
    // Stored, and as a deflated block of stored bytes.
    const std::string packed = '\x01' + little_endian(length) + little_endian(static_cast<std::uint16_t>(~length)) + content;
    Kept kept("record", content + packed);
    kept.fetch({0, kept.server.asset.size()});
    const std::string hash = Net::HashText(content.data(), content.size());
    const auto read = [&](ByteRange range, bool deflated, std::uint64_t size, const std::string& sha256)
    {
        std::string plain;
        return UpdateFiles::ReadRecord(*kept.store, range, deflated, size, sha256, {}, [&](const std::uint8_t* data, std::size_t bytes)
        {
            plain.append(reinterpret_cast<const char*>(data), bytes);
            return true;
        }) && plain == content;
    };
    const ByteRange stored{0, length};
    const ByteRange deflated{length, kept.server.asset.size()};
    CHECK(read(stored, false, length, hash) && read(deflated, true, length, hash));
    CHECK(!read(stored, false, length, kFirst) && !read(stored, false, length + 1u, hash) && !read(stored, false, length - 1u, hash));
    CHECK(!read({deflated.begin, deflated.end - 1}, true, length, hash) && !read(stored, true, length, hash));
}

TEST(updates, a_pack_says_what_makes_a_file)
{
    const std::string text = "file " + kFirst + " 40\nwhole 0 40\nimage 40 60 " + kSecond + "\nsomething new 1 2\nchunks 100 48 2\n" +
        "source 1.6.7 Update.zip.pack 500\nfile " + kSecond + " 30\nwhole 400 30\nbytes 430 70 " + kThird + "\n";
    UpdatePack::Index index;
    CHECK(read_index(text, 1000, index));
    CHECK(index.sources.size() == 2 && index.sources[0].size == 1000 && index.sources[1].tag == "1.6.7" &&
        index.sources[1].asset == "Update.zip.pack" && index.sources[1].size == 500);
    const auto first = UpdatePack::RecordsOf(index, kFirst);
    CHECK(first.size() == 3 && first[1].way == UpdatePack::Way::Image && first[1].from == kSecond && first[1].size == 40 &&
        first[2].way == UpdatePack::Way::Chunks && first[2].count == 2 && first[2].from.empty());
    const auto second = UpdatePack::RecordsOf(index, kSecond);
    CHECK(second.size() == 2 && second[1].source == 1 && second[1].offset == 430 && second[1].packed == 70);
    CHECK(UpdatePack::RecordsOf(index, kThird).empty());

    const std::string file = "file " + kFirst + " 40\n";
    for (const std::string& wrong : {std::string("whole 0 40\n"), file + "whole 990 40\n", file + "whole 1001 1\n", file + "whole 0 0\n",
             file + "whole 0\n", file + "whole x 4\n", file + "whole -1 4\n", file + "whole 0 18446744073709551616\n",
             file + "image 0 4\n", file + "image 0 4 " + kSecond.substr(1) + "\n", file + "chunks 0 4 4294967296\n",
             file + "source 1.6.7 a.pack 500\nwhole 0 4\n", std::string("file 1234 40\n"), std::string("source 1.6.7 ../a 5\n"),
             std::string("source 1.6.7 a/b 5\n"), std::string("source 1..2 a 5\n"), std::string("source  a 5\n")})
        CHECK(!read_index(wrong, 1000, index), "%s", wrong.c_str());

    // Cut or changed, it is refused, or says nothing that lies outside of a pack.
    tests::Random random;
    for (unsigned step = 0; step != 2000; ++step)
    {
        std::string damaged = text.substr(0, step < text.size() ? step + 1 : text.size());
        if (step >= text.size())
            for (unsigned change = 1 + random.below(3); change; --change)
                damaged[random.below(static_cast<unsigned>(damaged.size()))] = static_cast<char>(random.below(128));
        if (!read_index(damaged, 1000, index))
            continue;
        for (const UpdatePack::Record& record : index.records)
        {
            CHECK(record.source < index.sources.size());
            const std::uint64_t whole = index.sources[record.source].size;
            CHECK(record.packed && record.packed <= whole && record.offset <= whole - record.packed, "step %u", step);
        }
    }
}

TEST(updates, the_head_of_a_pack)
{
    const std::string head = std::string(UpdatePack::Magic) + little_endian(100u) + little_endian(200u);
    std::uint32_t packed = 0;
    std::uint32_t unpacked = 0;
    CHECK(UpdatePack::ParseHead(bytes_of(head), packed, unpacked) && packed == 100 && unpacked == 200);
    CHECK(!UpdatePack::ParseHead(bytes_of(head).first(head.size() - 1), packed, unpacked));
    for (const std::string& wrong : {std::string("GRZPACK2") + little_endian(100u) + little_endian(200u),
             std::string(UpdatePack::Magic) + little_endian(0u) + little_endian(200u),
             std::string(UpdatePack::Magic) + little_endian(100u) + little_endian(UpdatePack::MaximumIndexBytes + 1)})
        CHECK(!UpdatePack::ParseHead(bytes_of(wrong), packed, unpacked));
}

// Against every way there is, over small made-up packs.
TEST(updates, the_cheapest_way_is_a_chain_that_begins_with_what_is_held)
{
    tests::Random random;
    const std::string nothing; // what a whole record is made of
    for (unsigned step = 0; step != 500; ++step)
    {
        std::vector<std::string> files;
        std::map<std::string, std::uint64_t> reached; // file -> the least that makes it
        for (char letter = 'a'; letter != 'g'; ++letter)
        {
            files.emplace_back(64, letter);
            if (!random.below(4))
                reached[files.back()] = 0;
        }
        const std::map<std::string, std::uint64_t> held = reached;
        reached[nothing] = 0;

        UpdatePack::Index index;
        for (unsigned count = random.below(14); count; --count)
        {
            const std::string& target = files[random.below(6)];
            const std::string from = random.below(4) ? files[random.below(6)] : nothing;
            index.records.push_back({.way = from.empty() ? random.below(3) ? UpdatePack::Way::Whole : UpdatePack::Way::Chunks : UpdatePack::Way::Bytes,
                .packed = 1 + random.below(100), .target = target, .from = from});
        }
        std::ranges::stable_sort(index.records, {}, &UpdatePack::Record::target);
        for (std::size_t round = 0; round != files.size(); ++round)
            for (const UpdatePack::Record& record : index.records)
                if (record.way != UpdatePack::Way::Chunks && reached.contains(record.from))
                {
                    const std::uint64_t cost = reached[record.from] + record.packed;
                    std::uint64_t& least = reached.try_emplace(record.target, cost).first->second;
                    least = std::min(least, cost);
                }

        for (const std::string& target : files)
        {
            const UpdatePack::Route route = UpdatePack::Cheapest(index, target,
                [&](const std::string& name) { return held.contains(name); }, [](const UpdatePack::Record& record) { return record.packed; });
            if (held.contains(target) || !reached.contains(target))
            {
                CHECK(route.records.empty() && !route.cost, "step %u", step);
                continue;
            }
            CHECK(!route.records.empty() && route.cost == reached[target], "step %u", step);
            std::uint64_t cost = 0;
            std::string at = route.records.empty() ? target : route.records.front()->from;
            CHECK(at.empty() || held.contains(at), "step %u", step);
            for (const UpdatePack::Record* record : route.records)
            {
                CHECK(record->from == at && record->way != UpdatePack::Way::Chunks, "step %u", step);
                at = record->target;
                cost += record->packed;
            }
            CHECK(at == target && cost == route.cost, "step %u", step);
        }
    }
}

TEST(updates, a_whole_record_is_unpacked_as_it_comes)
{
    const std::string frame = frame_of('x', 200);
    const auto unpacked = [](const std::string& bytes, std::uint64_t size, std::size_t step, std::string& made)
    {
        const UpdatePack::Record record{.way = UpdatePack::Way::Whole, .packed = bytes.size(), .target = kFirst, .size = size};
        made.clear();
        return UpdatePack::UnpackWhole(record, [&](const UpdatePack::Sink& feed)
        {
            for (std::size_t at = 0; at < bytes.size(); at += step)
                if (!feed(reinterpret_cast<const std::uint8_t*>(bytes.data()) + at, std::min(step, bytes.size() - at)))
                    return false;
            return true;
        }, [&](const std::uint8_t* data, std::size_t length)
        {
            made.append(reinterpret_cast<const char*>(data), length);
            return true;
        });
    };
    std::string made;
    for (std::size_t step = 1; step != 12; ++step)
    {
        CHECK(unpacked(frame, 200, step, made) && made == std::string(200, 'x'), "%zu", step);
        CHECK(!unpacked(frame.substr(0, frame.size() - 1), 200, step, made), "%zu", step);
        CHECK(!unpacked(frame + 'x', 200, step, made), "%zu", step);
        CHECK(!unpacked(frame, 199, step, made) && !unpacked(frame, 201, step, made), "%zu", step);
    }
    const std::string stored = made_bytes(300);
    CHECK(unpacked(stored, stored.size(), 7, made) && made == stored);

    std::vector<std::uint8_t> output;
    std::string error;
    const UpdatePack::Record record{.way = UpdatePack::Way::Whole, .packed = frame.size(), .target = kFirst, .size = 200};
    CHECK(UpdatePack::Make(record, bytes_of(frame), {}, output, error) && text_of(output) == std::string(200, 'x'));
    CHECK(!UpdatePack::Make(record, bytes_of(frame).first(4), {}, output, error) && !error.empty());
}

TEST(updates, chunks_come_out_of_their_frames)
{
    const ChunkPack pack = chunk_pack();
    UpdatePack::Chunks chunks;
    std::string error;
    CHECK(UpdatePack::ParseChunks(pack.record, bytes_of(pack.table), pack.bytes.size(), chunks, error) && error.empty());
    CHECK(chunks.map.chunks.size() == pack.chunks.size() && chunks.places.back() == pack.bytes.size());

    // Every run of the target, its frames fed in pieces of every size.
    for (std::uint64_t begin = 0; begin < pack.target.size(); begin += 13)
        for (std::uint64_t end = begin + 1; end <= pack.target.size(); end += 29)
        {
            const ByteRange range = UpdatePack::FramesOf(chunks, {.targetOffset = begin, .length = end - begin});
            const std::string frames = pack.bytes.substr(range.begin, range.end - range.begin);
            const std::size_t step = 1 + static_cast<std::size_t>((begin + end) % 17);
            UpdatePack::Frames reader(chunks, range);
            std::uint64_t first = pack.target.size();
            std::string made;
            for (std::size_t at = 0; at < frames.size(); at += step)
                CHECK(reader.Feed(bytes_of(frames).subspan(at, std::min(step, frames.size() - at)),
                    [&](const ContentChunks::Chunk& chunk, UpdatePack::Bytes content)
                    {
                        first = std::min(first, chunk.offset);
                        made += text_of(content);
                        return true;
                    }));
            CHECK(!reader.Damaged() && first <= begin && first + made.size() >= end && pack.target.compare(first, made.size(), made) == 0);
        }

    // A table that says something else than the target.
    const auto wrong = [&](std::size_t place, std::uint32_t value, std::uint64_t packSize)
    {
        std::string table = pack.table;
        table.replace(place, 4, little_endian(value));
        return !UpdatePack::ParseChunks(pack.record, bytes_of(table), packSize, chunks, error) && !error.empty();
    };
    CHECK(wrong(0, 41, pack.bytes.size()) && wrong(0, 0, pack.bytes.size()) && wrong(4, 0, pack.bytes.size()));
    CHECK(wrong(4, 41, pack.bytes.size()) && wrong(4, 40, pack.bytes.size() - 1));
    CHECK(!UpdatePack::ParseChunks(pack.record, bytes_of(pack.table).first(pack.table.size() - 1), pack.bytes.size(), chunks, error));

    CHECK(UpdatePack::ParseChunks(pack.record, bytes_of(pack.table), pack.bytes.size(), chunks, error));
    UpdatePack::Frames reader(chunks, {chunks.places[1], chunks.places[2]});
    CHECK(!reader.Feed(bytes_of(std::string(10, 'z')), [](const ContentChunks::Chunk&, UpdatePack::Bytes) { return true; }));
    CHECK(reader.Damaged());
}

TEST(updates, a_program_that_moved_is_worked_out)
{
    const ProgramPatch patch;
    std::vector<std::uint8_t> output;
    CHECK(patch.apply(output) && output == patch.after);
}

TEST(updates, what_a_patch_did_not_predict_is_corrected)
{
    ProgramPatch patch;
    patch.after[kCode + 0x1a0] += 3;
    ImagePatch::PutNumber(patch.streams[ImagePatch::StreamPlaces], kCode + 0x1a0);
    ImagePatch::PutNumber(patch.streams[ImagePatch::StreamPlaces], 1);
    patch.streams[ImagePatch::StreamCorrections].push_back(3);
    std::vector<std::uint8_t> output;
    CHECK(patch.apply(output) && output == patch.after);
}

TEST(updates, a_patch_for_another_file_or_cut_is_refused)
{
    std::vector<std::uint8_t> output;
    ProgramPatch other;
    other.before.push_back(0);
    CHECK(!other.apply(output));

    const ProgramPatch whole;
    for (const ImagePatch::Stream stream : {ImagePatch::StreamControl, ImagePatch::StreamExtra})
        for (std::size_t length = 0; length != whole.streams[stream].size(); ++length)
        {
            ProgramPatch cut;
            cut.streams[stream].resize(length);
            CHECK(!cut.apply(output), "%zu", length);
        }
}

TEST(updates, relocated_addresses_are_written_as_they_were_read)
{
    const std::vector<std::uint32_t> addresses{0x1008, 0x1010, 0x1ff8, 0x3000, 0x3ff0};
    const std::vector<std::uint8_t> table = ImagePatch::WriteRelocations(addresses);
    std::vector<std::uint8_t> program = program_of(0, static_cast<std::uint32_t>(table.size()));
    std::ranges::copy(table, program.begin() + kCode + 0x100);
    ImagePatch::Image image;
    std::vector<std::uint32_t> read;
    CHECK(ImagePatch::ParseImage(program, image) && ImagePatch::ReadRelocations(program, image, read) && read == addresses);
    program[kCode + 0x100 + 4] ^= 1; // the length of the first block
    CHECK(!ImagePatch::ReadRelocations(program, image, read));
}

TEST(updates, a_journal_names_one_snapshot)
{
    const std::filesystem::path root = tests::scratch_path() / "updates" / "journal";
    const std::filesystem::path backup = UpdateJournal::Backups(root) / "2026-12-24_10-00-00_1.6.8";
    CHECK(!UpdateJournal::Unfinished(root) && UpdateJournal::Backup(root).empty());
    std::filesystem::create_directories(root / ".dead-air-x64");
    CHECK(UpdateJournal::Begin(root, backup) && UpdateJournal::Unfinished(root));
    CHECK(UpdateJournal::Backup(root).empty()); // there is no such snapshot
    std::filesystem::create_directories(backup / "files");
    CHECK(UpdateJournal::Backup(root) == backup);

    const std::filesystem::path journal = root / ".dead-air-x64" / "update-journal.txt";
    std::filesystem::create_directories(root / "files");
    std::filesystem::create_directories(UpdateJournal::Backups(root) / "files");
    for (const std::string& wrong : {std::string(), std::string("."), std::string(".."), std::string("../.."), "x/../" + backup.filename().string(),
             std::string("..\\backups"), std::string("C:"), std::string(20, '\0'), std::string("\xff\xfe\x31"), "\n" + backup.filename().string()})
    {
        put(journal, wrong);
        CHECK(UpdateJournal::Unfinished(root) && UpdateJournal::Backup(root).empty(), "%s", wrong.c_str());
    }
    UpdateJournal::End(root);
    CHECK(!UpdateJournal::Unfinished(root));
}

std::string hash_of(std::string_view bytes) { return Net::HashText(bytes.data(), bytes.size()); }

// ---- an update put in place ---------------------------------------------------------------------------------------------------

using Files = std::map<std::string, std::string>; // what lies under each name

std::string manifest_text(const Files& files, const std::string& version, const std::string& base = {})
{
    std::string text = "schema=dead-air-refined.update/" + std::string(base.empty() ? "1" : "2") + "\nversion=" + version + "\n";
    if (!base.empty())
        text += "kind=patch\nbase=" + base + "\n";
    for (const auto& [name, bytes] : files)
        text += hash_of(bytes) + "\t" + std::to_string(bytes.size()) + "\t" + name + "\n";
    return text;
}

// A ZIP that packs nothing.
std::string zip_of(const std::vector<std::pair<std::string, std::string>>& files)
{
    std::string bytes, directory;
    for (const auto& [name, content] : files)
    {
        const std::string sizes = little_endian<std::uint32_t>(0) + little_endian(static_cast<std::uint32_t>(content.size())) +
            little_endian(static_cast<std::uint32_t>(content.size())) + little_endian(static_cast<std::uint16_t>(name.size()));
        const std::string fields = little_endian<std::uint16_t>(20) + std::string(8, '\0') + sizes;
        directory += "PK\1\2" + little_endian<std::uint16_t>(20) + fields + std::string(12, '\0') +
            little_endian(static_cast<std::uint32_t>(bytes.size())) + name;
        bytes += "PK\3\4" + fields + little_endian<std::uint16_t>(0) + name + content;
    }
    const auto count = little_endian(static_cast<std::uint16_t>(files.size()));
    return bytes + directory + "PK\5\6" + std::string(4, '\0') + count + count + little_endian(static_cast<std::uint32_t>(directory.size())) +
        little_endian(static_cast<std::uint32_t>(bytes.size())) + std::string(2, '\0');
}

// An installation of 1.0.0 and the update to 1.0.1 that changes a file, adds one and drops one with its folder.
struct Installed
{
    std::filesystem::path root;
    Files before{{"game.bin", "one"}, {"gamedata/kept.lua", "the same"}, {"gamedata/old/gone.lua", "dropped"},
        {".dead-air-x64/port-version.txt", "1.0.0\n"}};
    Files after{{"game.bin", "two and more"}, {"gamedata/kept.lua", "the same"}, {"gamedata/new.lua", "added"},
        {".dead-air-x64/port-version.txt", "1.0.1\n"}};

    explicit Installed(const char* name) : root(tests::scratch_path() / "updates" / name)
    {
        std::filesystem::remove_all(root);
        for (const auto& [file, bytes] : before)
            lay(file, bytes);
        lay("appdata/user.ltx", "of the player");
    }

    void lay(const std::string& name, const std::string& bytes) const
    {
        std::filesystem::create_directories((root / name).parent_path());
        put(root / name, bytes);
    }

    bool holds(const Files& files) const
    {
        const auto same = [&](const auto& file) { return std::filesystem::exists(root / file.first) && content_of(root / file.first) == file.second; };
        return std::ranges::all_of(files, same) && content_of(root / "appdata/user.ltx") == "of the player";
    }
    bool is_old() const { return holds(before) && !std::filesystem::exists(root / "gamedata/new.lua"); }
    bool is_new() const { return holds(after) && !std::filesystem::exists(root / "gamedata/old"); }
    bool clean() const { return !UpdateJournal::Unfinished(root) && (!std::filesystem::exists(UpdateJournal::Backups(root)) || std::filesystem::is_empty(UpdateJournal::Backups(root))); }

    UpdateApply::Update update(const std::string& archive) const
    {
        lay(".dead-air-x64/update-cache/1.0.1/update.zip", archive);
        UpdateApply::Update made{root, root / ".dead-air-x64/update-cache/1.0.1/update.zip", "1.0.1", "sha256:" + hash_of(archive), {}, {}};
        for (const auto& [name, bytes] : before)
            made.held.push_back(name);
        return made;
    }
    std::string whole() const
    {
        std::vector<std::pair<std::string, std::string>> files(after.begin(), after.end());
        files.emplace_back("appdata/", "");
        files.emplace_back(UpdateArchive::ManifestName, manifest_text(after, "1.0.1"));
        return zip_of(files);
    }
    std::string patch(std::string base = "1.0.0") const
    {
        return zip_of({{"game.bin", after.at("game.bin")}, {"gamedata/new.lua", "added"}, {".dead-air-x64/port-version.txt", "1.0.1\n"},
            {UpdateArchive::ManifestName, manifest_text(after, "1.0.1", base)}});
    }
};

TEST(updates, an_archive_brings_the_new_version_and_nothing_of_the_old_one)
{
    for (const bool patch : {false, true})
    {
        const Installed game("apply");
        game.lay(".dead-air-x64/patch-rejected.txt", "1.0.1");
        CHECK(UpdateApply::Run(game.update(patch ? game.patch() : game.whole())) == UpdateApply::Done);
        CHECK(game.is_new() && game.clean());
        CHECK(!std::filesystem::exists(game.root / ".dead-air-x64/patch-rejected.txt"));
    }
}

TEST(updates, a_program_of_linux_is_marked_as_one)
{
    Installed game("apply_program");
    game.after["game.bin"] = "\x7f" "ELF and the rest";
    CHECK(UpdateApply::Run(game.update(game.whole())) == UpdateApply::Done && game.is_new());
#ifndef _WIN32
    const auto runs = [&](const char* name) { return (std::filesystem::status(game.root / name).permissions() & std::filesystem::perms::others_exec) != std::filesystem::perms::none; };
    CHECK(runs("game.bin") && !runs("gamedata/new.lua"));
#endif
}

TEST(updates, a_patch_that_does_not_fit_changes_nothing)
{
    const Installed game("apply_patch");
    game.lay("gamedata/kept.lua", "changed by hand");
    CHECK(UpdateApply::Run(game.update(game.patch())) == UpdateApply::PatchDoesNotFit);
    CHECK(content_of(game.root / ".dead-air-x64/patch-rejected.txt") == "1.0.1");
    CHECK(content_of(game.root / "game.bin") == "one" && content_of(game.root / "gamedata/kept.lua") == "changed by hand" && game.clean());
    // The whole archive puts it right.
    CHECK(UpdateApply::Run(game.update(game.whole())) == UpdateApply::Done && game.is_new() && game.clean());
}

TEST(updates, a_wrong_archive_changes_nothing)
{
    const Installed game("apply_wrong");
    UpdateApply::Update update = game.update(game.whole());
    update.digest.back() ^= 1;
    CHECK(UpdateApply::Run(update) == UpdateApply::NoArchive && game.is_old());
    CHECK(UpdateApply::Run(game.update("no archive at all, but longer than its end")) == UpdateApply::BrokenArchive && game.is_old());
    CHECK(UpdateApply::Run(game.update(game.whole().substr(0, 200))) == UpdateApply::BrokenArchive && game.is_old());

    const std::string manifest = manifest_text(game.after, "1.0.1");
    std::vector<std::pair<std::string, std::string>> files(game.after.begin(), game.after.end());
    files.emplace_back(UpdateArchive::ManifestName, manifest);
    auto more = files, less = files, other = files;
    more.emplace_back("gamedata/stowaway.lua", "x");
    less.erase(less.begin());
    other[1].second += "!";
    for (const auto& wrong : {more, less, other})
        CHECK(UpdateApply::Run(game.update(zip_of(wrong))) == UpdateApply::WrongContents && game.is_old());
    for (const char* name : {"../outside.txt", "/outside.txt", "C:outside.txt", "gamedata/../../outside.txt", "gamedata//twice.lua"})
    {
        auto out = files;
        out.emplace_back(name, "x");
        CHECK(UpdateApply::Run(game.update(zip_of(out))) == UpdateApply::BrokenArchive && game.is_old(), "%s", name);
    }
    CHECK(!std::filesystem::exists(game.root.parent_path() / "outside.txt") && game.clean());
}

TEST(updates, the_work_between_is_put_right_or_undone)
{
    const Installed game("apply_between");
    game.lay(".dead-air-x64/managed-files.txt", "old list");
    UpdateApply::Update update = game.update(game.whole());
    update.records = {".dead-air-x64/managed-files.txt"};
    const auto work = [&](const int code)
    {
        return [&game, code](const std::filesystem::path& stage)
        {
            CHECK(game.is_new() && content_of(stage / "gamedata/new.lua") == "added");
            std::filesystem::remove(game.root / "gamedata/new.lua");
            game.lay("gamedata/kept.lua", "written over");
            game.lay(".dead-air-x64/managed-files.txt", "new list");
            return code;
        };
    };
    CHECK(UpdateApply::Run(update, work(UpdateApply::MaintenanceFailed)) == UpdateApply::MaintenanceFailed);
    CHECK(game.is_old() && content_of(game.root / ".dead-air-x64/managed-files.txt") == "old list" && game.clean());
    CHECK(UpdateApply::Run(update, work(UpdateApply::Done)) == UpdateApply::Done);
    CHECK(game.is_new() && content_of(game.root / ".dead-air-x64/managed-files.txt") == "new list" && game.clean());
}

TEST(updates, an_update_that_was_cut_off_is_put_back)
{
    // The work between ends as a power cut does: nothing after it is run.
    struct Cut
    {
    };
    const Installed game("apply_cut");
    const auto cut = [&](const auto& archive)
    {
        try
        {
            UpdateApply::Run(game.update(archive), [](const std::filesystem::path&) -> int { throw Cut(); });
        }
        catch (const Cut&)
        {
        }
        return UpdateJournal::Unfinished(game.root) && !game.is_old();
    };
    CHECK(cut(game.whole()));
    CHECK(UpdateApply::Recover(game.root) && game.is_old() && game.clean());
    CHECK(UpdateApply::Recover(game.root)); // nothing is left to put back

    // The next update puts it back itself.
    CHECK(cut(game.patch()) && UpdateApply::Run(game.update(game.patch())) == UpdateApply::Done && game.is_new() && game.clean());

    // A snapshot that lacks a part is left as it is, and the player is told where the setup is.
    const Installed broken("apply_broken");
    UpdateApply::Update update = broken.update(broken.whole());
    try
    {
        UpdateApply::Run(update, [](const std::filesystem::path&) -> int { throw Cut(); });
    }
    catch (const Cut&)
    {
    }
    std::filesystem::remove(UpdateJournal::Backup(broken.root) / "files/game.bin");
    CHECK(!UpdateApply::Recover(broken.root) && UpdateJournal::Unfinished(broken.root));
    CHECK(UpdateApply::Run(update) == UpdateApply::NotRecovered);
    CHECK(UpdateApply::FailureText(broken.root, UpdateApply::NotRecovered, false).contains(UpdateJournal::SetupPage));
    UpdateApply::Forget(broken.root);
    CHECK(broken.clean() && content_of(broken.root / "game.bin") == "two and more");
}

// The list of the game's own files, each with the bytes it is made of.
std::string game_list(const std::vector<std::pair<std::string, std::string>>& files)
{
    std::string text = std::string("schema=") + ContentManifest::SchemaGame + "\ngame=0.98b\nrelease=game-0.98b\n[files]\n";
    for (const auto& [place, bytes] : files)
        text += hash_of(bytes) + "\t" + std::to_string(bytes.size()) + "\t" + place + "\n";
    return text;
}

TEST(updates, the_files_of_the_game_are_beside_the_bundles)
{
    ContentManifest::Manifest manifest;
    std::string error;
    CHECK(ContentManifest::AddGame(game_list({{"database/levels.xdb0", "levels"}, {"fsgame.ltx", "paths"}}), manifest, error), "%s", error.c_str());
    CHECK(manifest.bundles.size() == 2);
    if (manifest.bundles.size() != 2)
        return;
    CHECK(manifest.bundles[0].OfGame() && manifest.bundles[0].name == "levels.xdb0" && manifest.bundles[0].releaseTag == "game-0.98b");
    CHECK(manifest.bundles[1].place == "fsgame.ltx" && manifest.bundles[1].size == 5);

    const std::string bundle = "xtra_dead_air_x64_content_sounds_01_0123456789abcdef.xdb0";
    for (const std::string& place : {std::string("../levels.xdb0"), std::string("database/../../levels.xdb0"), std::string("/levels.xdb0"),
             std::string("C:/levels.xdb0"), std::string("database\\levels.xdb0"), std::string("database//levels.xdb0"), std::string("database/"),
             std::string(".dead-air-x64/content-manifest.txt"), std::string(""), std::string("other/fsgame.ltx"), "database/" + bundle})
    {
        CHECK(!ContentManifest::AddGame(game_list({{place, "bytes"}}), manifest, error), "%s", place.c_str());
        CHECK(manifest.bundles.size() == 2);
    }
    CHECK(!ContentManifest::AddGame(game_list({}), manifest, error));

    // A game of the player's own has no such list.
    CHECK(ContentManifest::AddGameFile(tests::scratch_path() / "updates" / "no-such-list.txt", manifest, error) && manifest.bundles.size() == 2);
}

// Nothing is fetched here: the installed module has every file of the release, one of them under another path.
TEST(updates, a_module_says_what_stopped_it)
{
    using Result = ModuleUpdate::Result;
    const std::filesystem::path root = tests::scratch_path() / "updates" / "module";
    std::filesystem::remove_all(root);
    const std::string manifest = "[module]", texture = made_bytes(2000);
    put(root / "installed" / "mod.ltx", manifest);
    put(root / "installed" / "old" / "a.dds", texture);
    std::filesystem::create_directories(root / "payload");
    put(root / "taken", "a file where the folder should be");
    const auto update = [&](const char* payload) {
        ModuleUpdate::Release release;
        for (const auto& [path, bytes] : {std::pair{"mod.ltx", &manifest}, std::pair{"gamedata/textures/a.dds", &texture}})
            release.files.push_back({.path = path, .sha256 = hash_of(*bytes), .size = bytes->size()});
        return ModuleUpdate(std::move(release), root / "installed", root / payload, root / "fetched");
    };
    std::atomic<std::uint64_t> done{}, total{};
    std::string error;

    ModuleUpdate whole = update("payload");
    CHECK(whole.Prepare({done, total}, {}, error) == Result::Done && whole.Reused() == 2 && !whole.DownloadBytes(), "%s", error.c_str());
    CHECK(whole.Build({done, total}, {}, error) == Result::Done && error.empty());
    CHECK(content_of(root / "payload" / "gamedata" / "textures" / "a.dds") == texture);

    CHECK(update("taken").Prepare({done, total}, {}, error) == Result::Disk && !error.empty());
    std::stop_source closed;
    closed.request_stop();
    CHECK(update("payload").Prepare({done, total}, closed.get_token(), error) == Result::Cancelled);
}

// path::string() throws for a name the code page of the system lacks, and nobody would catch it.
TEST(updates, a_file_of_the_player_ends_no_pass)
{
    const std::filesystem::path root = tests::scratch_path() / "updates" / "names";
    std::filesystem::remove_all(root);
    const ContentPaths::Layout paths{root};
    const std::filesystem::path own(u8"\u043c\u043e\u0451 \u65e5\u672c \U0001f4e6.xdb0");
    const std::string retired = "xtra_dead_air_x64_content_sounds_01_0123456789abcdef.xdb0", bytes = "levels";
    CHECK(ContentManifest::PlainName(root / own).empty() && ContentManifest::PlainName(root / retired) == retired);

    ContentManifest::Manifest manifest;
    std::string error;
    CHECK(ContentManifest::AddGame(game_list({{"database/levels.xdb0", bytes}}), manifest, error), "%s", error.c_str());
    put(root / "database" / "levels.xdb0", bytes);
    put(root / "database" / retired, "retired");
    put(root / "database" / own, "own");
    put(paths.Cache() / own, "own");
    put(paths.Cache() / hash_of("unwanted"), "unwanted");

    ContentResolver::Plan plan;
    CHECK(ContentResolver::Resolve(manifest, paths, {}, plan, error), "%s", error.c_str());
    CHECK(plan.Complete() && plan.obsolete.size() == 1 && plan.obsolete.front() == retired);
    ContentResolver::CollectCache(paths, manifest, plan, 0);
    CHECK(!std::filesystem::exists(paths.Cache() / hash_of("unwanted")));
    CHECK(content_of(paths.Cache() / own) == "own" && content_of(root / "database" / own) == "own");
}

TEST(updates, a_file_of_the_game_is_put_where_there_is_none)
{
    const std::filesystem::path root = tests::scratch_path() / "updates" / "game";
    std::filesystem::remove_all(root);
    const ContentPaths::Layout paths{root};
    const std::string levels = made_bytes(4000), sounds = made_bytes(3000, 8), list = "paths";
    ContentManifest::Manifest manifest;
    std::string error;
    CHECK(ContentManifest::AddGame(
        game_list({{"database/levels.xdb0", levels}, {"database/sounds.xdb0", sounds}, {"fsgame.ltx", list}}), manifest, error));

    // The levels are a mod's, the sounds are not there, the paths came down before.
    put(root / "database" / "levels.xdb0", "of a mod");
    put(paths.Cache() / hash_of(list), list);
    ContentResolver::Plan plan;
    CHECK(ContentResolver::Resolve(manifest, paths, {}, plan, error));
    CHECK(plan.jobs.size() == 2);
    if (plan.jobs.size() != 2)
        return;
    CHECK(plan.satisfied.size() == 1 && plan.jobs[0].bundle.name == "sounds.xdb0" && !plan.jobs[0].cached && plan.jobs[1].cached);
    CHECK(plan.bytesToFetch == sounds.size() && plan.bytesToMove == list.size());

    put(paths.Cache() / hash_of(sounds), sounds);
    CHECK(ContentResolver::Resolve(manifest, paths, {}, plan, error) && plan.bytesToFetch == 0);
    const ContentCommit::Result result = ContentCommit::Run(manifest, plan, paths, {});
    CHECK(result.ok && result.installed == 2, "%s", result.error.c_str());
    CHECK(content_of(root / "database" / "sounds.xdb0") == sounds && content_of(root / "fsgame.ltx") == list);
    CHECK(content_of(root / "database" / "levels.xdb0") == "of a mod");

    // A check the player asks for looks at the bytes.
    ContentResolver::Options whole;
    whole.checkGame = true;
    CHECK(ContentResolver::Resolve(manifest, paths, whole, plan, error) && plan.jobs.size() == 1);
}
