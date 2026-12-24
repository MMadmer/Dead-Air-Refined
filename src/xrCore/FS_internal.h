#ifndef FS_internalH
#define FS_internalH
#pragma once

#include "lzhuf.h"
#include "Platform/File.h"

#include <io.h>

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
        // (Not inherited: a program the engine starts and that outlives it would keep the file.)
        m_file = fopen(name, "wbN");
        if (!m_file)
        {
            string1024 error;
            xr_strerror(errno, error, sizeof(error));
            Msg("! Can't write file: '%s'. Error: '%s'.", name, error);
        }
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
            check(!_fseeki64(m_file, static_cast<s64>(pos), SEEK_SET));
    }
    size_t tell() override { return m_file ? static_cast<size_t>(_ftelli64(m_file)) : 0; }
    bool valid() override
    {
        if (m_file)
            check(!fflush(m_file));
        return m_file;
    }
    void flush() override
    {
        if (m_file)
            check(!fflush(m_file) && !_commit(_fileno(m_file)));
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
