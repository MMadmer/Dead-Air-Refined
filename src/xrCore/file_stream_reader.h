#ifndef FILE_STREAM_READER_H
#define FILE_STREAM_READER_H

#include "stream_reader.h"

class CFileStreamReader : public CStreamReader
{
    using inherited = CStreamReader;

private:
    HANDLE m_file_handle;

public:
    virtual void construct(pcstr file_name, const size_t& window_size);
    void destroy() override;
};

#endif // FILE_STREAM_READER_H
