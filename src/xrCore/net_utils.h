#pragma once
#ifndef _INCDEF_NETUTILS_H_
#define _INCDEF_NETUTILS_H_
#include <string.h>
#include <string_view>
#include "xrCore/xr_types.h"
#include "xrCore/xrstring.h"
#include "client_id.h"
#include "xrCommon/xr_string.h"

// fwd. decl.
template <class T> struct _vector3;
using Fvector = _vector3<float>;
template <class T> struct _vector4;
using Fvector4 = _vector4<float>;

const u32 NET_PacketSizeLimit = 16 * 1024;

// What was written is the first `count` bytes: only they are copied, and nothing is known of the others.
struct NET_Buffer
{
    u8 data[NET_PacketSizeLimit];
    u32 count{};

    NET_Buffer() {}
    NET_Buffer(const NET_Buffer& other) { *this = other; }
    NET_Buffer& operator=(const NET_Buffer& other)
    {
        memmove(data, other.data, other.count);
        count = other.count;
        return *this;
    }
};

class NET_Packet
{
    template <typename T>
    void write(const T& value)
    {
        w(&value, sizeof(value));
    }

    bool m_overrun{};
    bool m_tells{true};

    void overrun(pcstr action, u32 count);
    // The string at the reading position; the position goes past its end.
    std::string_view zero_terminated();
    void read_string(pstr dest, u32 size);

public:
    NET_Buffer B;
    u32 r_pos{};

    // `tells`: a reader that goes past the end is named in the log. Who asks r_good instead has no need of it.
    void construct(const void* data, u32 size, bool tells = true)
    {
        B.count = 0;
        r_pos = 0;
        m_overrun = false;
        m_tells = tells;
        if (size)
            w(data, size);
    }

    // writing - main
    void w_begin(u16 type)
    {
        B.count = 0;
        w_u16(type);
    }

    void w(const void* data, u32 count)
    {
        VERIFY(data && count);
        // An overrun would corrupt the memory after the packet and, on its way to a save, the save itself.
        R_ASSERT2(count < NET_PacketSizeLimit && B.count < NET_PacketSizeLimit - count, "NET_Packet write overflow");
        memcpy(B.data + B.count, data, count);
        B.count += count;
    }
    void w_seek(u32 pos, const void* p, u32 count);
    u32 w_tell() { return B.count; }

    // writing - utilities
    void w_float(float a) { write(a); }
    void w_vec3(const Fvector& a) { w(&a, 3 * sizeof(float)); }
    void w_vec4(const Fvector4& a) { w(&a, 4 * sizeof(float)); }
    void w_u64(u64 a) { write(a); }
    void w_s64(s64 a) { write(a); }
    void w_u32(u32 a) { write(a); }
    void w_s32(s32 a) { write(a); }
    void w_u16(u16 a) { write(a); }
    void w_s16(s16 a) { write(a); }
    void w_u8(u8 a) { write(a); }
    void w_s8(s8 a) { write(a); }

    void w_float_q16(float a, float min, float max);
    void w_float_q8(float a, float min, float max);
    void w_angle16(float a);
    void w_angle8(float a);
    void w_dir(const Fvector& D);
    void w_sdir(const Fvector& D);
    void w_stringZ(pcstr S) { w(S, u32(xr_strlen(S)) + 1); }
    void w_stringZ(const shared_str& value) { w(value ? value.c_str() : "", u32(value.size()) + 1); }
    void w_matrix(Fmatrix& M);

    void w_clientID(ClientID& C) { w_u32(C.value()); }

    void w_chunk_open8(u32& position);
    void w_chunk_close8(u32 position);

    void w_chunk_open16(u32& position);
    void w_chunk_close16(u32 position);

    // reading. What is asked for past the end comes as zeros, and the packet stands at its end then: a damaged record, or
    // one of another class, costs what it is about and never the game.
    // Whether everything read since construct or r_begin was there.
    bool r_good() const { return !m_overrun; }
    void r_begin(u16& type);
    void r_seek(u32 pos);
    u32 r_tell() { return r_pos; }

    void r(void* p, u32 count);
    bool r_eof() { return r_pos >= B.count; }
    u32 r_elapsed() { return r_eof() ? 0 : B.count - r_pos; }
    void r_advance(u32 size);

    // reading - utilities
    void r_vec3(Fvector& A);
    void r_vec4(Fvector4& A);
    void r_float(float& A) { r(&A, sizeof(A)); }
    void r_u64(u64& A) { r(&A, sizeof(A)); }
    void r_s64(s64& A) { r(&A, sizeof(A)); }
    void r_u32(u32& A) { r(&A, sizeof(A)); }
    void r_s32(s32& A) { r(&A, sizeof(A)); }
    void r_u16(u16& A) { r(&A, sizeof(A)); }
    void r_s16(s16& A) { r(&A, sizeof(A)); }
    void r_u8(u8& A) { r(&A, sizeof(A)); }
    void r_s8(s8& A) { r(&A, sizeof(A)); }

    // IReader compatibility
    Fvector r_vec3();
    Fvector4 r_vec4();
    float r_float_q8(float min, float max);
    float r_float_q16(float min, float max);
    float r_float();
    u64 r_u64();
    s64 r_s64();
    u32 r_u32();
    s32 r_s32();
    u16 r_u16();
    s16 r_s16();
    u8 r_u8();
    s8 r_s8();

    void r_float_q16(float& A, float min, float max);
    void r_float_q8(float& A, float min, float max);
    void r_angle16(float& A);
    void r_angle8(float& A);
    void r_dir(Fvector& A);

    void r_sdir(Fvector& A);
    void r_stringZ(xr_string& dest);
    void r_stringZ(shared_str& dest);
    template <u32 size>
    void r_stringZ(char (&dest)[size])
    {
        read_string(dest, size);
    }

    void skip_stringZ();

    void r_matrix(Fmatrix& M);
    void r_clientID(ClientID& C);

};

#endif /*_INCDEF_NETUTILS_H_*/
