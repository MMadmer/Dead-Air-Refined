// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// NET_Packet: the bytes of every value, which saves and the scripts of old mods hold, and what a copy carries.
#include "xrCore/xrCore.h"
#include "xrCore/net_utils.h"

#include "check.h"

#include <initializer_list>

namespace
{
bool holds(const NET_Packet& packet, std::initializer_list<int> bytes)
{
    if (packet.B.count != bytes.size())
        return false;
    const u8* written = packet.B.data;
    for (const int byte : bytes)
    {
        if (*written++ != byte)
            return false;
    }
    return true;
}
} // namespace

TEST(packet, values_are_raw_bytes_one_after_another)
{
    NET_Packet packet;
    packet.w_begin(0x0201);
    packet.w_u8(3);
    packet.w_s8(-1);
    packet.w_u32(0x07060504);
    packet.w_float(1.f);
    packet.w_stringZ("ab");
    packet.w_stringZ(shared_str("c"));
    packet.w_stringZ(shared_str());
    CHECK(holds(packet, { 1, 2, 3, 0xff, 4, 5, 6, 7, 0, 0, 0x80, 0x3f, 'a', 'b', 0, 'c', 0, 0 }));

    u16 type;
    packet.r_begin(type);
    CHECK(type == 0x0201);
    CHECK(packet.r_u8() == 3);
    CHECK(packet.r_s8() == -1);
    CHECK(packet.r_u32() == 0x07060504);
    CHECK(packet.r_float() == 1.f);
    string16 letters;
    packet.r_stringZ(letters);
    CHECK(xr_strcmp(letters, "ab") == 0);
    shared_str letter;
    packet.r_stringZ(letter);
    CHECK(letter == shared_str("c"));
    packet.skip_stringZ();
    CHECK(packet.r_eof() && packet.r_elapsed() == 0);
}

TEST(packet, quantised_values_keep_their_encoding)
{
    NET_Packet packet;
    packet.w_begin(0);
    packet.w_float_q8(0.5f, 0.f, 1.f);
    packet.w_float_q16(0.5f, 0.f, 1.f);
    CHECK(holds(packet, { 0, 0, 0x80, 0x00, 0x80 }));

    u16 type;
    packet.r_begin(type);
    CHECK_NEAR(packet.r_float_q8(0.f, 1.f), 0.5f, 0.003f);
    CHECK_NEAR(packet.r_float_q16(0.f, 1.f), 0.5f, 0.0001f);
}

TEST(packet, a_chunk_says_its_own_size)
{
    NET_Packet packet;
    packet.w_begin(0);
    u32 chunk;
    packet.w_chunk_open16(chunk);
    packet.w_u32(0);
    packet.w_chunk_close16(chunk);
    CHECK(holds(packet, { 0, 0, 4, 0, 0, 0, 0, 0 }));
}

TEST(packet, a_copy_is_read_from_the_same_place)
{
    NET_Packet packet;
    packet.w_begin(7);
    packet.w_u32(42);
    u16 type;
    packet.r_begin(type);

    NET_Packet copy = packet;
    CHECK(copy.B.count == 6 && copy.r_u32() == 42);
    CHECK(packet.r_u32() == 42);
}
