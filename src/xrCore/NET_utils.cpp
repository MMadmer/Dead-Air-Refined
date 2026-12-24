#include "stdafx.h"
#pragma hdrstop
#include "net_utils.h"
#include "xrCommon/math_funcs.h"
#include "xrCore/_compressed_normal.h"

namespace
{
[[noreturn]] void packet_overflow(pcstr what, u32 position, u32 requested, u32 size)
{
    const auto message =
        make_string("NET_Packet %s overflow: position=%u, requested=%u, size=%u", what, position, requested, size);
    Msg("! %s", message.c_str());
    xrDebug::LogStackTrace("NET_Packet overflow");
    xrDebug::DoExit(message);
}
} // namespace

// writing

void NET_Packet::w_float_q16(float a, float min, float max)
{
    VERIFY(a >= min && a <= max);
    float q = (a - min) / (max - min);
    w_u16(u16(iFloor(q * 65535.f + 0.5f)));
}

void NET_Packet::w_float_q8(float a, float min, float max)
{
    VERIFY(a >= min && a <= max);
    float q = (a - min) / (max - min);
    w_u8(u8(iFloor(q * 255.f + 0.5f)));
}

void NET_Packet::w_angle16(float a) { w_float_q16(angle_normalize(a), 0, PI_MUL_2); }
void NET_Packet::w_angle8(float a) { w_float_q8(angle_normalize(a), 0, PI_MUL_2); }
void NET_Packet::w_dir(const Fvector& D) { w_u16(pvCompress(D)); }

void NET_Packet::w_sdir(const Fvector& D)
{
    Fvector C;
    float mag = D.magnitude();
    if (mag > EPS_S)
    {
        C.div(D, mag);
    }
    else
    {
        C.set(0, 0, 1);
        mag = 0;
    }
    w_dir(C);
    w_float(mag);
}

void NET_Packet::w_matrix(Fmatrix& M)
{
    w_vec3(M.i);
    w_vec3(M.j);
    w_vec3(M.k);
    w_vec3(M.c);
}

void NET_Packet::w_chunk_open8(u32& position)
{
    position = w_tell();
    w_u8(0);
}

void NET_Packet::w_chunk_close8(u32 position)
{
    u32 size = u32(w_tell() - position) - sizeof(u8);
    VERIFY(size < 256);
    u8 _size = (u8)size;
    w_seek(position, &_size, sizeof(_size));
}

void NET_Packet::w_chunk_open16(u32& position)
{
    position = w_tell();
    w_u16(0);
}

void NET_Packet::w_chunk_close16(u32 position)
{
    u32 size = u32(w_tell() - position) - sizeof(u16);
    VERIFY(size < 65536);
    u16 _size = (u16)size;
    w_seek(position, &_size, sizeof(_size));
}

void NET_Packet::w_seek(u32 pos, const void* p, u32 count)
{
    R_ASSERT2(pos <= B.count && count <= B.count - pos, "NET_Packet write over what is not written yet");
    std::memcpy(&B.data[pos], p, count);
}

// reading
void NET_Packet::r_begin(u16& type)
{
    r_pos = 0;
    r_u16(type);
}

void NET_Packet::r_seek(u32 pos)
{
    if (pos > B.count)
        packet_overflow("seek", pos, 0, B.count);
    r_pos = pos;
}

void NET_Packet::r(void* p, u32 count)
{
    VERIFY(p && count);
    if (count > r_elapsed())
        packet_overflow("read", r_pos, count, B.count);
    std::memcpy(p, &B.data[r_pos], count);
    r_pos += count;
}

void NET_Packet::r_advance(u32 size)
{
    if (size > r_elapsed())
        packet_overflow("advance", r_pos, size, B.count);
    r_pos += size;
}

pcstr NET_Packet::read_string(u32& length)
{
    const pcstr string = pcstr(B.data + r_pos);
    const void* const end = memchr(string, 0, r_elapsed());
    if (!end)
        packet_overflow("string", r_pos, r_elapsed() + 1, B.count);
    length = u32(pcstr(end) - string);
    r_pos += length + 1;
    return string;
}

void NET_Packet::read_string(pstr dest, u32 size)
{
    u32 length;
    const pcstr string = read_string(length);
    R_ASSERT2(length < size, "buffer overrun");
    std::memcpy(dest, string, length + 1);
}

// reading - utilities
void NET_Packet::r_vec3(Fvector& A) { r(&A, sizeof(Fvector)); }
void NET_Packet::r_vec4(Fvector4& A) { r(&A, sizeof(Fvector4)); }

// IReader compatibility
Fvector NET_Packet::r_vec3()
{
    Fvector A;
    r_vec3(A);
    return (A);
}

Fvector4 NET_Packet::r_vec4()
{
    Fvector4 A;
    r_vec4(A);
    return (A);
}

float NET_Packet::r_float_q8(float min, float max)
{
    float A;
    r_float_q8(A, min, max);
    return A;
}

float NET_Packet::r_float_q16(float min, float max)
{
    float A;
    r_float_q16(A, min, max);
    return A;
}

float NET_Packet::r_float()
{
    float A;
    r_float(A);
    return (A);
} // float

u64 NET_Packet::r_u64()
{
    u64 A = 0;
    r_u64(A);
    return (A);
} // qword (8b)

s64 NET_Packet::r_s64()
{
    s64 A = 0;
    r_s64(A);
    return (A);
} // qword (8b)

u32 NET_Packet::r_u32()
{
    u32 A = 0;
    r_u32(A);
    return (A);
} // dword (4b)

s32 NET_Packet::r_s32()
{
    s32 A = 0;
    r_s32(A);
    return (A);
} // dword (4b)

u16 NET_Packet::r_u16()
{
    u16 A = 0;
    r_u16(A);
    return (A);
} // word (2b)

s16 NET_Packet::r_s16()
{
    s16 A = 0;
    r_s16(A);
    return (A);
} // word (2b)

u8 NET_Packet::r_u8()
{
    u8 A = 0;
    r_u8(A);
    return (A);
} // byte (1b)

s8 NET_Packet::r_s8()
{
    s8 A = 0;
    r_s8(A);
    return (A);
}

void NET_Packet::r_float_q16(float& A, float min, float max)
{
    u16 val = 0;
    r_u16(val);
    A = (float(val) * (max - min)) / 65535.f + min; // floating-point-error possible
    VERIFY((A >= min - EPS_S) && (A <= max + EPS_S));
}

void NET_Packet::r_float_q8(float& A, float min, float max)
{
    u8 val = 0;
    r_u8(val);
    A = (float(val) / 255.0001f) * (max - min) + min; // floating-point-error possible
    VERIFY((A >= min) && (A <= max));
}

void NET_Packet::r_angle16(float& A) { r_float_q16(A, 0, PI_MUL_2); }
void NET_Packet::r_angle8(float& A) { r_float_q8(A, 0, PI_MUL_2); }
void NET_Packet::r_dir(Fvector& A)
{
    u16 t = 0;
    r_u16(t);
    pvDecompress(A, t);
}

void NET_Packet::r_sdir(Fvector& A)
{
    u16 t;
    float s;
    r_u16(t);
    r_float(s);
    pvDecompress(A, t);
    A.mul(s);
}

void NET_Packet::r_stringZ(xr_string& dest)
{
    u32 length;
    const pcstr string = read_string(length);
    dest.assign(string, length);
}

void NET_Packet::r_stringZ(shared_str& dest)
{
    u32 length;
    dest = read_string(length);
}

void NET_Packet::skip_stringZ()
{
    u32 length;
    read_string(length);
}

void NET_Packet::r_matrix(Fmatrix& M)
{
    r_vec3(M.i);
    M._14_ = 0;
    r_vec3(M.j);
    M._24_ = 0;
    r_vec3(M.k);
    M._34_ = 0;
    r_vec3(M.c);
    M._44_ = 1;
}

void NET_Packet::r_clientID(ClientID& C)
{
    u32 tmp;
    r_u32(tmp);
    C.set(tmp);
}
