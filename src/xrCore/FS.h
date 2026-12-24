#pragma once
// FS.h: interface for the CFS class.
//
//////////////////////////////////////////////////////////////////////

#ifndef fsH
#define fsH
#include "xr_types.h"
#include "_bitwise.h"
#include "_compressed_normal.h"
#include "_vector2.h"
#include "_vector3d.h"
#include "_vector4.h"
#include "_color.h"
#include "xrCommon/math_funcs.h"
#include "xrCommon/xr_stack.h"

#include <algorithm>
#include <cstring>
#include <string_view>

#define CFS_CompressMark (1ul << 31ul)
#define CFS_HeaderChunkID (666)

void VerifyPath(pcstr path);

//------------------------------------------------------------------------------------
// Write
//------------------------------------------------------------------------------------
class IWriter
{
private:
    xr_stack<size_t> chunk_pos;

public:
    xr_string fName;

public:
    IWriter() = default;
    virtual ~IWriter() { R_ASSERT3(chunk_pos.empty(), "Opened chunk not closed.", fName.c_str()); }
    // kernel
    virtual void seek(size_t pos) = 0;
    virtual size_t tell() = 0;

    virtual void w(const void* ptr, size_t count) = 0;

    // generalized writing functions
    IC void w_u64(u64 d) { w(&d, sizeof(u64)); }
    IC void w_u32(u32 d) { w(&d, sizeof(u32)); }
    IC void w_u16(u16 d) { w(&d, sizeof(u16)); }
    IC void w_u8(u8 d) { w(&d, sizeof(u8)); }
    IC void w_s64(s64 d) { w(&d, sizeof(s64)); }
    IC void w_s32(s32 d) { w(&d, sizeof(s32)); }
    IC void w_s16(s16 d) { w(&d, sizeof(s16)); }
    IC void w_s8(s8 d) { w(&d, sizeof(s8)); }
    IC void w_float(float d) { w(&d, sizeof(float)); }
    IC void w_string(const char* p)
    {
        w(p, xr_strlen(p));
        w_u8(13);
        w_u8(10);
    }
    IC void w_stringZ(const char* p) { w(p, xr_strlen(p) + 1); }
    IC void w_stringZ(const shared_str& p)
    {
        w(p.c_str() ? p.c_str() : "", p.size());
        w_u8(0);
    }
    IC void w_stringZ(shared_str& p)
    {
        w(p.c_str() ? p.c_str() : "", p.size());
        w_u8(0);
    }
    IC void w_stringZ(const xr_string& p)
    {
        w(p.c_str(), p.size());
        w_u8(0);
    }
    IC void w_fcolor(const Fcolor& v) { w(&v, sizeof(Fcolor)); }
    IC void w_fvector4(const Fvector4& v) { w(&v, sizeof(Fvector4)); }
    IC void w_fvector3(const Fvector3& v) { w(&v, sizeof(Fvector3)); }
    IC void w_fvector2(const Fvector2& v) { w(&v, sizeof(Fvector2)); }
    IC void w_ivector4(const Ivector4& v) { w(&v, sizeof(Ivector4)); }
    IC void w_ivector3(const Ivector3& v) { w(&v, sizeof(Ivector3)); }
    IC void w_ivector2(const Ivector2& v) { w(&v, sizeof(Ivector2)); }
    // quant writing functions
    IC void w_float_q16(float a, float min, float max)
    {
        VERIFY(a >= min && a <= max);
        float q = (a - min) / (max - min);
        w_u16(u16(iFloor(q * 65535.f + .5f)));
    }
    IC void w_float_q8(float a, float min, float max)
    {
        VERIFY(a >= min && a <= max);
        float q = (a - min) / (max - min);
        w_u8(u8(iFloor(q * 255.f + .5f)));
    }
    IC void w_angle16(float a) { w_float_q16(angle_normalize(a), 0, PI_MUL_2); }
    IC void w_angle8(float a) { w_float_q8(angle_normalize(a), 0, PI_MUL_2); }
    IC void w_dir(const Fvector& D) { w_u16(pvCompress(D)); }
    void w_sdir(const Fvector& D);
    void __cdecl w_printf(const char* format, ...);
    void VPrintf(const char* format, va_list args);

    // generalized chunking
    u32 align();
    void open_chunk(u32 type);
    void close_chunk();
    size_t chunk_size(); // returns size of currently opened chunk, 0 otherwise
    void w_compressed(void* ptr, size_t count);
    void w_chunk(u32 type, void* data, size_t size);
    virtual bool valid() { return true; }
    virtual void flush() = 0;
};

class CMemoryWriter final : public IWriter
{
    u8* data;
    size_t position;
    size_t mem_size;
    size_t file_size;

    friend ICF void memory_writer_write_packet(
        CMemoryWriter& writer, u16 size, const void* packetData)
    {
        const size_t recordSize = sizeof(size) + size;
        if (writer.position > writer.mem_size || recordSize > writer.mem_size - writer.position)
        {
            writer.w(&size, sizeof(size));
            writer.w(packetData, size);
            return;
        }

        std::memcpy(writer.data + writer.position, &size, sizeof(size));
        std::memcpy(writer.data + writer.position + sizeof(size), packetData, size);
        writer.position += recordSize;
        if (writer.position > writer.file_size)
            writer.file_size = writer.position;
    }

public:
    CMemoryWriter()
    {
        data = nullptr;
        position = 0;
        mem_size = 0;
        file_size = 0;
    }

    ~CMemoryWriter() override;

    // kernel
    void w(const void* ptr, size_t count) override;

    void seek(size_t pos) override { position = pos; }
    size_t tell() override { return position; }
    void reserve(size_t capacity);
    // specific
    IC u8* pointer() const { return data; }
    IC size_t size() const { return file_size; }
    IC void clear()
    {
        file_size = 0;
        position = 0;
    }
#pragma warning(push)
#pragma warning(disable : 4995)
    IC void free()
    {
        file_size = 0;
        position = 0;
        mem_size = 0;
        xr_free(data);
    }
#pragma warning(pop)
    bool save_to(pcstr fn) const;
    void flush() override {}
};

//------------------------------------------------------------------------------------
// Read
//------------------------------------------------------------------------------------

// A stream of bytes in memory. It never leaves them: what is asked for past the end is read as zeroes, the stream stays
// at its end, and the log tells of the first time.
class IReader
{
protected:
    char* data{};
    size_t Pos{}; // never past Size
    size_t Size{};
    size_t iterpos{}; // of a chunk opened by the iterator: where the next one begins in its parent

public:
    IReader() = default;
    IReader(void* _data, size_t _size, size_t _iterpos = 0) : data(static_cast<char*>(_data)), Size(_size), iterpos(_iterpos) {}
    virtual ~IReader() = default;

    [[nodiscard]] bool eof() const { return Pos >= Size; }
    [[nodiscard]] intptr_t elapsed() const { return static_cast<intptr_t>(Size - Pos); }
    [[nodiscard]] size_t tell() const { return Pos; }
    [[nodiscard]] size_t length() const { return Size; }
    [[nodiscard]] void* pointer() const { return data + Pos; }
    [[nodiscard]] void* begin() const { return data; }
    [[nodiscard]] void* end() const { return data + Size; }

    void seek(size_t ptr)
    {
        if (ptr > Size) [[unlikely]]
            return stop_at_end("seek", ptr);
        Pos = ptr;
    }
    // Back when `cnt` is negative.
    void advance(ptrdiff_t cnt)
    {
        const size_t to = Pos + static_cast<size_t>(cnt);
        if (to > Size) [[unlikely]]
            return stop_at_end("advance", static_cast<size_t>(cnt));
        Pos = to;
    }
    void rewind() { Pos = 0; }

    void r(void* p, size_t cnt)
    {
        if (cnt > Size - Pos) [[unlikely]]
            return r_past_end(p, cnt);
        std::memcpy(p, data + Pos, cnt);
        Pos += cnt;
    }
    // The next bytes in place, null when there are fewer of them.
    [[nodiscard]] const void* r_view(size_t cnt)
    {
        if (cnt > Size - Pos)
            return nullptr;
        const void* const view = data + Pos;
        Pos += cnt;
        return view;
    }
    // How many of the `count` records a file speaks of, each of `record` bytes at least, begin inside the stream.
    [[nodiscard]] size_t fits(size_t count, size_t record)
    {
        const size_t there = (Size - Pos + record - 1) / record;
        if (count <= there) [[likely]]
            return count;
        tell_overrun("a count", count);
        return there;
    }
    // The same for records that are read where they lie: as many as lie there whole.
    [[nodiscard]] u32 whole(u32 count, size_t record)
    {
        const size_t there = size_t(elapsed()) / record;
        if (count <= there) [[likely]]
            return count;
        tell_overrun("a count", count);
        return u32(there);
    }
    // The bytes ahead, the stream left where it is; zeroes past the end.
    void peek(void* p, size_t cnt) const
    {
        const size_t there = std::min(cnt, Size - Pos);
        std::memcpy(p, data + Pos, there);
        std::memset(static_cast<u8*>(p) + there, 0, cnt - there);
    }

    Fvector r_vec3()
    {
        Fvector tmp;
        r(&tmp, 3 * sizeof(float));
        return tmp;
    }
    Fvector4 r_vec4()
    {
        Fvector4 tmp;
        r(&tmp, 4 * sizeof(float));
        return tmp;
    }
    u64 r_u64() { return r_value<u64>(); }
    u32 r_u32() { return r_value<u32>(); }
    u16 r_u16() { return r_value<u16>(); }
    u8 r_u8() { return r_value<u8>(); }
    s64 r_s64() { return r_value<s64>(); }
    s32 r_s32() { return r_value<s32>(); }
    s16 r_s16() { return r_value<s16>(); }
    s8 r_s8() { return r_value<s8>(); }
    float r_float() { return r_value<float>(); }
    void r_fvector4(Fvector4& v) { r(&v, sizeof(Fvector4)); }
    void r_fvector3(Fvector3& v) { r(&v, sizeof(Fvector3)); }
    void r_fvector2(Fvector2& v) { r(&v, sizeof(Fvector2)); }
    void r_ivector4(Ivector4& v) { r(&v, sizeof(Ivector4)); }
    void r_ivector4(Ivector3& v) { r(&v, sizeof(Ivector3)); }
    void r_ivector4(Ivector2& v) { r(&v, sizeof(Ivector2)); }
    void r_fcolor(Fcolor& v) { r(&v, sizeof(Fcolor)); }
    float r_float_q16(float min, float max)
    {
        u16 val = r_u16();
        float A = (float(val) * (max - min)) / 65535.f + min; // floating-point-error possible
        VERIFY((A >= min - EPS_S) && (A <= max + EPS_S));
        return A;
    }
    float r_float_q8(float min, float max)
    {
        u8 val = r_u8();
        float A = (float(val) / 255.0001f) * (max - min) + min; // floating-point-error possible
        VERIFY((A >= min) && (A <= max));
        return A;
    }
    float r_angle16() { return r_float_q16(0, PI_MUL_2); }
    float r_angle8() { return r_float_q8(0, PI_MUL_2); }
    void r_dir(Fvector& A)
    {
        u16 t = r_u16();
        pvDecompress(A, t);
    }
    void r_sdir(Fvector& A)
    {
        u16 t = r_u16();
        float s = r_float();
        pvDecompress(A, t);
        A.mul(s);
    }

    // A line of text. One longer than the buffer is cut to it and told in the log.
    void r_string(char* dest, size_t tgt_sz);
    void r_string(xr_string& dest);
    // As r_string, but a line that does not fit leaves `dest` as it is and is `false`.
    [[nodiscard]] bool try_r_string(char* dest, size_t tgt_sz);

    // A string up to its zero, or up to the end of the stream when it has none.
    void r_stringZ(char* dest, size_t tgt_sz);
    void r_stringZ(shared_str& dest);
    void r_stringZ(xr_string& dest);
    void skip_stringZ();

    // Chunks: u32 id, u32 size, bytes.
    // The size of the chunk, the stream at its bytes; 0 when there is none.
    size_t find_chunk(u32 ID, bool* bCompressed = nullptr);
    // Exactly `dest_size` bytes: what the chunk lacks of them is zeroes, what it has beyond them is left.
    bool r_chunk_safe(u32 ID, void* dest, size_t dest_size);
    [[nodiscard]] IReader* open_chunk(u32 ID);
    // Closes `previous` and opens the chunk after it (the first one after none); null after the last.
    IReader* open_chunk_iterator(u32& ID, IReader* previous = nullptr);

    void close();

private:
    size_t m_next_chunk{}; // the one after the chunk found last: most readers ask for them in order
    bool m_overrun_told{};

    template <typename T>
    T r_value()
    {
        T value;
        r(&value, sizeof(value));
        return value;
    }

    void r_past_end(void* p, size_t cnt);
    void stop_at_end(pcstr action, size_t cnt);
    void tell_overrun(pcstr action, size_t cnt);
    [[nodiscard]] std::string_view line();
    [[nodiscard]] std::string_view zero_terminated();
};

#endif // fsH
