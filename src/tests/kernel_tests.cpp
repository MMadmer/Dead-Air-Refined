// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The small types of xrCore: strings and shared memory kept once, readers against damaged bytes, packets.
#include "xrCore/xrCore.h"
#include "xrCore/FS_internal.h"
#include "xrCore/lzhuf.h"
#include "xrCore/net_utils.h"

#include "check.h"

#include <format>
#include <thread>
#include <vector>

namespace
{
u32 references(const shared_str& text) { return text._get()->dwReference.load(); }

// Runs `work(thread)` on several threads at once.
template <typename Work>
void on_threads(const int count, Work&& work)
{
    std::vector<std::jthread> threads;
    for (int i = 0; i < count; ++i)
        threads.emplace_back([&work, i] { work(i); });
}

struct Reader : IReader
{
    std::vector<u8> bytes;

    explicit Reader(std::vector<u8> bytes_) : bytes(std::move(bytes_))
    {
        data = reinterpret_cast<char*>(bytes.data());
        Size = bytes.size();
    }
    explicit Reader(const CMemoryWriter& writer) : Reader(std::vector<u8>(writer.pointer(), writer.pointer() + writer.size())) {}
};
} // namespace

TEST(kernel, a_moved_string_gives_its_reference_away)
{
    const shared_str kept = "kernel_tests moved", other = "kernel_tests other";
    shared_str a = kept, b = other;
    CHECK(references(kept) == 2 && references(other) == 2);
    b = std::move(a);
    CHECK(!a && b == kept);
    CHECK(references(kept) == 2, "%u", references(kept));
    CHECK(references(other) == 1, "%u", references(other));

    shared_str& same = b;
    b = std::move(same);
    CHECK(b == kept && references(kept) == 2);

    std::vector<shared_str> list(5, kept);
    list.erase(list.begin());
    CHECK(references(kept) == 6, "%u", references(kept));
    list.clear();
    CHECK(references(kept) == 2);
}

TEST(kernel, strings_without_references_leave_the_pool)
{
    const auto count = [] { return g_pStringContainer->stat_economy().second; };
    g_pStringContainer->clean();
    const size_t before = count();
    {
        std::vector<shared_str> many;
        for (int i = 0; i < 20000; ++i)
            many.emplace_back(std::format("kernel_tests {}", i).c_str());
        CHECK(count() == before + many.size());
        g_pStringContainer->clean();
        CHECK(count() == before + many.size());
        bool found = true;
        for (int i = 0; i < 20000; ++i)
            found = found && many[i] == shared_str(std::format("kernel_tests {}", i).c_str());
        CHECK(found);
    }
    g_pStringContainer->clean();
    CHECK(count() == before, "%zu of %zu", count(), before);
    CHECK(!g_pStringContainer->verify_report());
}

TEST(kernel, threads_share_one_string)
{
    std::atomic<int> wrong{0};
    on_threads(8, [&](const int thread) {
        tests::Random random{unsigned(thread + 1)};
        std::vector<shared_str> held(64);
        for (int i = 0; i < 20000; ++i)
        {
            const std::string text = std::format("kernel_tests shared {}", random.below(500));
            shared_str& slot = held[random.below(64)];
            slot = text.c_str();
            wrong += text != slot.c_str();
            if (thread == 0 && i % 500 == 0)
                g_pStringContainer->clean();
        }
    });
    CHECK(!wrong);
    CHECK(!g_pStringContainer->verify_report());
}

TEST(kernel, shared_memory_is_kept_once)
{
    const std::vector<u32> values(1000, 7), others(1000, 8);
    ref_smem<u32> a, b, c;
    a.create(1, u32(values.size()), values.data());
    b.create(1, u32(values.size()), values.data());
    c.create(1, u32(others.size()), others.data());
    CHECK(a == b && a != c && a.ref_count() == 2 && c.ref_count() == 1);
    CHECK(a.size() == values.size() && a[999] == 7 && c[999] == 8);
    CHECK(size_t(*a) % 16 == 0);
    a = std::move(c);
    CHECK(b.ref_count() == 1 && a.ref_count() == 1 && !c);
}

TEST(kernel, a_string_that_was_never_set_is_an_empty_one)
{
    const shared_str none, text = "text";
    CHECK(xr_strcmp(none, "") == 0 && xr_strcmp(none, text) < 0 && xr_strcmp(text, none) > 0);
    CHECK(!none && none.empty() && !none.c_str());
}

TEST(kernel, text_without_its_zero_ends_with_the_stream)
{
    Reader reader({'a', 'b', 0, 'c', 'd', 'e'});
    char small[3];
    reader.r_stringZ(small, sizeof(small));
    CHECK(!strcmp(small, "ab"));
    xr_string rest;
    reader.r_stringZ(rest);
    CHECK(rest == "cde" && reader.eof());

    reader.seek(3);
    reader.r_stringZ(small, sizeof(small));
    CHECK(!strcmp(small, "cd") && reader.eof(), "%s", small);

    reader.seek(3);
    shared_str shared;
    reader.r_stringZ(shared);
    CHECK(!xr_strcmp(shared, "cde") && shared.size() == 3);
    reader.skip_stringZ();
    CHECK(reader.eof() && reader.tell() == 6);
}

TEST(kernel, a_checksum_is_one_however_the_bytes_are_cut)
{
    CHECK(crc32("123456789", 9) == 0xCBF43926);
    CHECK(crc32("", 0) == 0);

    std::vector<u8> bytes(1200);
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = u8(i * 167 + (i >> 3));

    // A byte at a time never reaches the wide path of long blocks.
    for (u32 start = 0; start < 17; ++start)
        for (u32 size = 0; size <= 1100; size += size < 300 ? 1 : 37)
        {
            u32 pieces = 0;
            for (u32 i = 0; i < size; ++i)
                pieces = crc32(&bytes[start + i], 1, pieces);
            CHECK(crc32(&bytes[start], size) == pieces, "%u bytes from %u", size, start);

            const u32 cut = size / 3;
            CHECK(crc32(&bytes[start + cut], size - cut, crc32(&bytes[start], cut)) == pieces, "%u bytes from %u in two", size, start);
        }

    constexpr pcstr path = "gamedata\\levels/l01_escape\\level.geom", letters = "gamedatalevelsl01_escapelevel.geom";
    CHECK(path_crc32(path, u32(xr_strlen(path))) == crc32(letters, u32(xr_strlen(letters))));
}

TEST(kernel, a_reader_stays_in_its_bytes)
{
    Reader reader({1, 2, 3, 4, 5, 6});
    reader.advance(4);
    CHECK(reader.r_u32() == 0x0605u && reader.eof());
    reader.advance(-2);
    CHECK(reader.tell() == 4);
    CHECK(!reader.r_view(3) && reader.tell() == 4);
    const u8* const view = static_cast<const u8*>(reader.r_view(2));
    CHECK(view && *view == 5 && reader.eof());
    reader.advance(-100);
    CHECK(reader.tell() == 6);
    reader.seek(100);
    CHECK(reader.tell() == 6 && reader.elapsed() == 0);
    u64 value = 1;
    reader.peek(&value, sizeof(value));
    CHECK(value == 0);
}

TEST(kernel, damaged_chunks_open_nothing_outside_the_file)
{
    CMemoryWriter writer;
    std::vector<u8> text(5000);
    for (size_t i = 0; i < text.size(); ++i)
        text[i] = u8(i * i / 7);
    writer.w_chunk(1, text.data(), text.size());
    writer.w_chunk(2 | CFS_CompressMark, text.data(), text.size());
    writer.w_chunk(3, text.data(), 11);
    const std::vector<u8> whole(writer.pointer(), writer.pointer() + writer.size());

    tests::Random random{17};
    for (int i = 0; i < 4000; ++i)
    {
        std::vector<u8> bytes = whole;
        for (unsigned n = 1 + random.below(4); n; --n)
            bytes[random.below(2) ? random.below(16) : random.below(unsigned(bytes.size()))] = u8(random.next() >> 8);
        bytes.resize(random.below(3) ? bytes.size() : random.below(unsigned(bytes.size())));
        Reader reader(std::move(bytes));
        const char* const begin = static_cast<const char*>(reader.begin());

        u32 id = 0;
        u64 sum = 0;
        for (IReader* chunk = reader.open_chunk_iterator(id); chunk; chunk = reader.open_chunk_iterator(id, chunk))
        {
            const char* const data = static_cast<const char*>(chunk->begin());
            if (data >= begin && data < begin + reader.length())
                CHECK(data + chunk->length() <= begin + reader.length());
            while (!chunk->eof())
                sum += chunk->r_u8();
        }
        for (u32 wanted = 0; wanted < 4; ++wanted)
        {
            if (IReader* chunk = reader.open_chunk(wanted))
            {
                sum += chunk->r_u32();
                chunk->close();
            }
        }
        CHECK(reader.tell() <= reader.length() && sum + 1);
    }
}

TEST(kernel, packed_bytes_that_lie_are_refused)
{
    std::vector<u8> text(3000, 'x');
    u8* packed = nullptr;
    size_t packed_size = 0;
    _compressLZ(&packed, &packed_size, text.data(), text.size());
    u8* back = nullptr;
    size_t size = 0;
    CHECK(_decompressLZ(&back, &size, packed, packed_size) && size == text.size() && !memcmp(back, text.data(), size));
    xr_free(back);
    CHECK(!_decompressLZ(&back, &size, packed, packed_size, text.size() - 1) && !back);
    CHECK(!_decompressLZ(&back, &size, packed, 3) && !back);
    const u32 huge = 0xffffffffu;
    memcpy(packed, &huge, sizeof(huge));
    CHECK(!_decompressLZ(&back, &size, packed, packed_size) && !back);
    xr_free(packed);
}

TEST(kernel, packets_give_their_strings_back)
{
    NET_Packet packet;
    packet.w_begin(1);
    const std::string name(300, 'n');
    packet.w_stringZ(name.c_str());
    packet.w_stringZ("");
    packet.w_stringZ(shared_str("last"));
    packet.w_u32(7);

    u16 type = 0;
    packet.r_begin(type);
    shared_str shared;
    packet.r_stringZ(shared);
    CHECK(type == 1 && name == shared.c_str());
    char text[8] = "unset";
    packet.r_stringZ(text);
    CHECK(!*text);
    packet.r_stringZ(text);
    CHECK(!strcmp(text, "last") && packet.r_u32() == 7 && packet.r_eof());
}

TEST(kernel, a_long_line_is_written_whole)
{
    CMemoryWriter writer;
    const std::string line(5000, 'l');
    writer.w_printf("%s\r\n", line.c_str());
    CHECK(writer.size() == line.size() + 2 && !memcmp(writer.pointer(), line.data(), line.size()));
}
