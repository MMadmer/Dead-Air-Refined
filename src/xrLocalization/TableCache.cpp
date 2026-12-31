// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "TableCache.h"

#include "TextFiles.h"

#include "xrCore/XMS/xms_core.h"

#include <algorithm>

namespace
{
constexpr u32 kMagic = 0x31435453;
// A version of its own with modules: the ids they define again over each other's ride after the table then, so that a start
// that reads the cache says them too. A change of what the table holds raises both.
constexpr u32 kVersion = 8;
constexpr u32 kVersionOfModules = 9;
constexpr u32 kMostStrings = 1'000'000;
constexpr size_t kLongestString = 1024 * 1024;
constexpr size_t kHeaderSize = sizeof(u32) * 5;

u32 version() { return XMS::Active() ? kVersionOfModules : kVersion; }

// The string where it lies in the cache, or nullptr when the cache is not whole.
pcstr read_string(IReader& reader)
{
    if (reader.eof())
        return nullptr;

    const pcstr text = static_cast<pcstr>(reader.pointer());
    const void* const terminator = std::memchr(text, 0, reader.elapsed());
    if (!terminator)
        return nullptr;

    const size_t length = static_cast<pcstr>(terminator) - text;
    if (length > kLongestString)
        return nullptr;

    reader.advance(length + 1);
    return text;
}
} // namespace

namespace Localization::TableCache
{
u32 signature_of(const xr_vector<Language>& asked, const CodePage page)
{
    const u32 head[] = {version(), u32(page)};
    u32 sum = crc32(head, sizeof(head));
    for (const Language& one : asked)
    {
        const u32 own_page = u32(one.page);
        sum = crc32(one.folder.data(), u32(one.folder.size()), sum);
        sum = crc32(&own_page, sizeof(own_page), sum);
        for (const FS_File& file : text_files(one.folder))
        {
            sum = crc32(file.name.data(), u32(file.name.size()), sum);
            sum = crc32(&file.size, sizeof(file.size), sum);
            sum = crc32(&file.time_write, sizeof(file.time_write), sum);
        }
    }
    // The same files in another order of the modules are another table.
    return sum ^ XMS::CompositionHash();
}

bool load(const pcstr path, const u32 signature, STRING_TABLE_MAP& strings, STRING_TABLE_CLASHES& clashes)
{
    IReader* reader = FS.r_open(path);
    if (!reader)
        return false;

    STRING_TABLE_MAP read;
    STRING_TABLE_CLASHES read_clashes;
    bool valid = reader->elapsed() >= static_cast<intptr_t>(kHeaderSize);
    u32 count = 0;
    u32 content = 0;
    if (valid)
    {
        valid = reader->r_u32() == kMagic;
        valid = valid && reader->r_u32() == version();
        valid = valid && reader->r_u32() == signature;
        content = reader->r_u32();
        // The signature only proves that the files are the same; this covers what the cache holds itself, so that a torn
        // one is made anew.
        valid = valid && crc32(reader->pointer(), u32(reader->elapsed())) == content;
        count = valid ? reader->r_u32() : 0;
        valid = valid && count <= kMostStrings;
    }

    if (valid)
        read.reserve(count);
    for (u32 i = 0; valid && i < count; ++i)
    {
        const pcstr id = read_string(*reader);
        const pcstr value = id ? read_string(*reader) : nullptr;
        valid = value && read.emplace(id, value).second;
    }
    if (valid && version() == kVersionOfModules)
    {
        const u32 clash_count = reader->elapsed() >= static_cast<intptr_t>(sizeof(u32)) ? reader->r_u32() : u32(-1);
        valid = clash_count <= kMostStrings;
        for (u32 i = 0; valid && i < clash_count; ++i)
        {
            pcstr fields[5]{};
            for (pcstr& field : fields)
                valid = valid && (field = read_string(*reader));
            if (valid)
                read_clashes.push_back({fields[0], fields[1], fields[2], fields[3], fields[4]});
        }
    }
    valid = valid && reader->eof();
    FS.r_close(reader);

    if (!valid)
        return false;

    strings.swap(read);
    clashes.swap(read_clashes);
    // With the checksum of the content: a report of symbols in place of letters is compared by it with a table made anew.
    Msg("StringTable: loaded cache with %u strings, content crc[%08X]", count, content);
    return true;
}

void save(const pcstr path, const u32 signature, const STRING_TABLE_MAP& strings, const STRING_TABLE_CLASHES& clashes)
{
    CMemoryWriter payload;
    payload.w_u32(static_cast<u32>(strings.size()));
    // By id: one content is one file, and one checksum in the log.
    xr_vector<const STRING_TABLE_MAP::value_type*> sorted;
    sorted.reserve(strings.size());
    for (const auto& string : strings)
        sorted.push_back(&string);
    std::ranges::sort(sorted, [](const auto* a, const auto* b) { return xr_strcmp(a->first, b->first) < 0; });
    for (const auto* string : sorted)
    {
        payload.w_stringZ(string->first);
        payload.w_stringZ(string->second);
    }
    if (version() == kVersionOfModules)
    {
        payload.w_u32(static_cast<u32>(clashes.size()));
        for (const STRING_TABLE_CLASH& clash : clashes)
            for (const shared_str& field : {clash.id, clash.loser, clash.loser_file, clash.winner, clash.winner_file})
                payload.w_stringZ(field);
    }
    const u32 content = crc32(payload.pointer(), u32(payload.size()));
    Msg("StringTable: rebuilt %zu strings, content crc[%08X]", strings.size(), content);

    CMemoryWriter writer;
    writer.w_u32(kMagic);
    writer.w_u32(version());
    writer.w_u32(signature);
    writer.w_u32(content);
    writer.w(payload.pointer(), payload.size());

    if (!writer.save_to(path))
        Msg("! StringTable: failed to update cache [%s]", path);
}
} // namespace Localization::TableCache
