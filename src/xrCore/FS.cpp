#include "stdafx.h"
#pragma hdrstop

#include "FS_internal.h"
#include "Platform/System.h"

#include <chrono>
#include <thread>

//////////////////////////////////////////////////////////////////////
// Tools
//////////////////////////////////////////////////////////////////////
//---------------------------------------------------
void VerifyPath(pcstr path)
{
    string1024 tmp;
    for (int i = 0; path[i]; i++)
    {
        if (path[i] != _DELIMITER || i == 0)
            continue;
        std::memcpy(tmp, path, i);
        tmp[i] = 0;
        Platform::make_folder(DiskName(tmp));
    }
}

void* FileDownload(pcstr name, size_t& size)
{
    const DiskName there(name);
    std::FILE* file = Platform::open_file(there, "rb");
    if (!file)
    {
        // (Another program may hold the file for a moment.)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        file = Platform::open_file(there, "rb");
    }
    const auto known = file ? Platform::file_size(file) : std::nullopt;
    if (!known)
    {
        if (file)
            std::fclose(file);
        return nullptr;
    }

    size = static_cast<size_t>(*known);
    u8* const buffer = xr_alloc<u8>(size);
    const size_t read = std::fread(buffer, 1, size, file);
    std::fclose(file);
    R_ASSERT3(read == size, "Can't read from file : ", name);
    return buffer;
}

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
//---------------------------------------------------
// memory
CMemoryWriter::~CMemoryWriter() { xr_free(data); }
void CMemoryWriter::reserve(size_t capacity)
{
    if (capacity <= mem_size)
        return;

    data = static_cast<u8*>(xr_realloc(data, capacity));
    mem_size = capacity;
}

void CMemoryWriter::w(const void* ptr, size_t count)
{
    if (position + count > mem_size)
    {
        // reallocate
        if (mem_size == 0)
            mem_size = 128;
        while (mem_size <= (position + count))
            mem_size *= 2;
        if (!data)
            data = (u8*)xr_malloc(mem_size);
        else
            data = (u8*)xr_realloc(data, mem_size);
    }
    std::memcpy(data + position, ptr, count);
    position += count;
    if (position > file_size)
        file_size = position;
}

bool CMemoryWriter::save_to(pcstr fn) const
{
    return FS.replace_file(fn, pointer(), size(), false);
}

void IWriter::open_chunk(u32 type)
{
    w_u32(type);
    chunk_pos.push(tell());
    w_u32(0); // the place for 'size'
}
void IWriter::close_chunk()
{
    VERIFY(!chunk_pos.empty());

    const size_t pos = tell();
    seek(chunk_pos.top());
    w_u32(u32(pos - chunk_pos.top() - 4));
    seek(pos);
    chunk_pos.pop();
}
size_t IWriter::chunk_size()
{
    if (chunk_pos.empty())
        return 0;
    return tell() - chunk_pos.top() - 4;
}

void IWriter::w_compressed(void* ptr, size_t count)
{
    u8* dest = nullptr;
    size_t dest_sz = 0;
    _compressLZ(&dest, &dest_sz, ptr, count);

    if (dest && dest_sz)
        w(dest, dest_sz);
    xr_free(dest);
}

void IWriter::w_chunk(u32 type, void* data, size_t size)
{
    open_chunk(type);
    if (type & CFS_CompressMark)
        w_compressed(data, size);
    else
        w(data, size);
    close_chunk();
}
void IWriter::w_sdir(const Fvector& D)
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
void IWriter::w_printf(const char* format, ...)
{
    va_list args;
    va_start(args, format);
    VPrintf(format, args);
    va_end(args);
}

void IWriter::VPrintf(const char* format, va_list args)
{
    va_list again;
    va_copy(again, args);
    char buf[1024];
    const int length = std::vsnprintf(buf, sizeof(buf), format, args);
    if (length >= static_cast<int>(sizeof(buf)))
    {
        xr_vector<char> whole(static_cast<size_t>(length) + 1);
        std::vsnprintf(whole.data(), whole.size(), format, again);
        w(whole.data(), static_cast<size_t>(length));
    }
    else if (length > 0)
        w(buf, static_cast<size_t>(length));
    va_end(again);
}

//---------------------------------------------------
// base stream
static IReader* open_chunk_bytes(u32 id, bool compressed, void* bytes, size_t size, size_t next)
{
    if (!compressed)
        return xr_new<IReader>(bytes, size, next);

    u8* unpacked = nullptr;
    size_t unpacked_size = 0;
    if (!_decompressLZ(&unpacked, &unpacked_size, bytes, size))
    {
        Msg("! IReader: the compressed chunk 0x%08x is damaged, skipped", id);
        return nullptr;
    }
    return xr_new<CTempReader>(unpacked, unpacked_size, next);
}

IReader* IReader::open_chunk(u32 ID)
{
    bool compressed;
    const size_t size = find_chunk(ID, &compressed);
    return size ? open_chunk_bytes(ID, compressed, pointer(), size, Pos + size) : nullptr;
}

void IReader::close()
{
    IReader* self = this;
    xr_delete(self);
}

size_t IReader::find_chunk(u32 ID, bool* bCompressed)
{
    constexpr size_t header = 2 * sizeof(u32);
    u32 type = 0;
    size_t size = 0;
    const auto read_header = [&]
    {
        type = r_u32();
        size = r_u32();
        return (type & ~CFS_CompressMark) == ID;
    };

    bool found = false;
    if (m_next_chunk && m_next_chunk + header <= Size)
    {
        Pos = m_next_chunk;
        found = read_header();
    }
    if (!found)
    {
        for (Pos = 0; Size - Pos >= header; Pos += size)
        {
            found = read_header();
            if (found || size > Size - Pos)
                break;
        }
    }

    m_next_chunk = 0;
    if (!found)
        return 0;

    if (size > Size - Pos)
    {
        if (type & CFS_CompressMark)
            return 0;
        // Models of mods end in a chunk that claims more than the file holds, their motion reference for one. What is
        // there is good, and a model without its motions ends the game.
        size = Size - Pos;
    }
    if (bCompressed)
        *bCompressed = (type & CFS_CompressMark) != 0;
    if (Pos + size < Size)
        m_next_chunk = Pos + size;
    return size;
}

bool IReader::r_chunk_safe(u32 ID, void* dest, size_t dest_size)
{
    const size_t size = find_chunk(ID);
    if (!size)
        return false;
    if (size != dest_size)
        Msg("! IReader: the chunk 0x%08x holds %zu bytes in place of %zu", ID, size, dest_size);
    const size_t there = std::min(size, dest_size);
    r(dest, there);
    std::memset(static_cast<u8*>(dest) + there, 0, dest_size - there);
    return true;
}

IReader* IReader::open_chunk_iterator(u32& ID, IReader* previous)
{
    if (previous)
    {
        seek(previous->iterpos);
        previous->close();
    }
    else
        rewind();

    if (Size - Pos < 2 * sizeof(u32))
        return nullptr;
    ID = r_u32();
    const size_t claimed = r_u32();
    const size_t size = std::min(claimed, Size - Pos);
    const bool compressed = (ID & CFS_CompressMark) != 0;
    if (size != claimed)
    {
        Msg("! IReader: the chunk 0x%08x claims %zu bytes, %zu are there", ID, claimed, size);
        if (compressed)
            return nullptr;
    }
    return open_chunk_bytes(ID, compressed, pointer(), size, Pos + size);
}

void IReader::tell_overrun(pcstr action, size_t cnt)
{
    if (m_overrun_told)
        return;
    m_overrun_told = true;
    Msg("! IReader: %s of %zu at %zu leaves the stream of %zu bytes", action, cnt, Pos, Size);
    xrDebug::LogStackTraceOnce("IReader overflow");
}

void IReader::r_past_end(void* p, size_t cnt)
{
    tell_overrun("read", cnt);
    peek(p, cnt);
    Pos = Size;
}

void IReader::stop_at_end(pcstr action, size_t cnt)
{
    tell_overrun(action, cnt);
    Pos = Size;
}

// The line at the stream, which is left past the line's end and the empty lines after it. The first byte is the line's
// whatever it is: a stream that begins with a line end gives it.
std::string_view IReader::line()
{
    const auto ends_line = [](char c) { return c == '\r' || c == '\n'; };
    const char* const begin = data + Pos;
    const char* const last = data + Size;
    if (begin == last)
        return {};
    const char* const end = std::find_if(begin + 1, last, ends_line);
    Pos = static_cast<size_t>(std::find_if_not(end, last, ends_line) - data);
    return {begin, end};
}

std::string_view IReader::zero_terminated()
{
    const char* const begin = data + Pos;
    const size_t left = Size - Pos;
    if (const void* const zero = left ? std::memchr(begin, 0, left) : nullptr)
    {
        const std::string_view text(begin, static_cast<const char*>(zero));
        Pos += text.size() + 1;
        return text;
    }
    tell_overrun("a string", left + 1);
    Pos = Size;
    return {begin, left};
}

static void copy_cut(std::string_view text, char* dest, size_t size)
{
    const size_t fits = std::min(text.size(), size - 1);
    if (fits != text.size())
        Msg("! IReader: a text of %zu bytes is cut to %zu: %.64s", text.size(), fits, xr_string(text.substr(0, 64)).c_str());
    std::memcpy(dest, text.data(), fits);
    dest[fits] = 0;
}

void IReader::r_string(char* dest, size_t tgt_sz) { copy_cut(line(), dest, tgt_sz); }
void IReader::r_string(xr_string& dest) { dest = line(); }

bool IReader::try_r_string(char* dest, size_t tgt_sz)
{
    const std::string_view text = line();
    if (text.size() >= tgt_sz)
        return false;
    copy_cut(text, dest, tgt_sz);
    return true;
}

void IReader::r_stringZ(char* dest, size_t tgt_sz) { copy_cut(zero_terminated(), dest, tgt_sz); }
void IReader::r_stringZ(shared_str& dest) { dest._set(zero_terminated()); }
void IReader::r_stringZ(xr_string& dest) { dest = zero_terminated(); }
void IReader::skip_stringZ() { std::ignore = zero_terminated(); }

//---------------------------------------------------
// temp stream
CTempReader::~CTempReader() { xr_free(data); }
//---------------------------------------------------
// file stream
CFileReader::CFileReader(pcstr name)
{
    data = static_cast<char*>(FileDownload(name, Size));
    R_ASSERT3(data, "can't open file : ", name);
}
CFileReader::~CFileReader() { xr_free(data); }
//---------------------------------------------------
// mapped file
CVirtualFileReader::CVirtualFileReader(pcstr name) : m_file(DiskName(name))
{
    R_ASSERT3(m_file, name, Platform::error_text(Platform::last_error()).c_str());
    data = const_cast<char*>(reinterpret_cast<const char*>(m_file.data()));
    Size = m_file.size();
}
