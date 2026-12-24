#ifndef FS_internalH
#define FS_internalH
#pragma once

#include "lzhuf.h"
#include "DiskFiles.h"

// The bytes of a file and their number; null when it cannot be opened.
void* FileDownload(pcstr name, size_t& size);

// Written as it comes. A write that fails ends the file: the rest is dropped, valid() says so, and FS.w_close() logs it.
class CFileWriter final : public IWriter
{
    FILE* m_file;

    void check(const bool done)
    {
        if (!done)
        {
            fclose(m_file);
            m_file = nullptr;
        }
    }

public:
    explicit CFileWriter(pcstr name)
    {
        R_ASSERT(name && name[0]);
        fName = name;
        VerifyPath(name);
        m_file = Platform::open_file(DiskName(name), "wb");
        if (!m_file)
            Msg("! Can't write file: '%s'. Error: '%s'.", name, std::generic_category().message(errno).c_str());
    }
    ~CFileWriter() override
    {
        if (m_file)
            fclose(m_file);
    }

    void w(const void* data, const size_t count) override
    {
        if (m_file && count)
            check(fwrite(data, 1, count, m_file) == count);
    }
    void seek(const size_t pos) override
    {
        if (m_file)
            check(Platform::seek_file(m_file, pos));
    }
    size_t tell() override { return m_file ? static_cast<size_t>(Platform::tell_file(m_file)) : 0; }
    bool valid() override
    {
        if (m_file)
            check(!fflush(m_file));
        return m_file;
    }
    void flush() override
    {
        if (m_file)
            check(Platform::flush_file(m_file));
    }
};

// It automatically frees memory after destruction
class CTempReader final : public IReader
{
public:
    CTempReader(void* _data, size_t _size, size_t _iterpos) : IReader(_data, _size, _iterpos) {}
    ~CTempReader() override;
};
class CFileReader final : public IReader
{
public:
    CFileReader(pcstr name);
    ~CFileReader() override;
};
class CVirtualFileReader final : public IReader
{
    Platform::FileMapping m_file;

public:
    CVirtualFileReader(pcstr name);
};

#endif
