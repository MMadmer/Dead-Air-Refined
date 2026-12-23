#ifndef FS_IMPL_H_INCLUDED
#define FS_IMPL_H_INCLUDED

// 1: default
// 1.5: check next chunk first heuristics
// 2: vector population heuristics
// 3: dynamic map population heuristics


// Uncomment to log time of find_chunk (search

#define FIND_CHUNK_AUTO_TIMER
#define FIND_CHUNK_COUNTER_FLUSH()

struct IReaderBase_Test
{
};

#pragma warning(push)
#pragma warning(disable : 4701)
template <typename T>
IC size_t IReaderBase<T>::find_chunk(u32 ID, bool* bCompressed)
{
    FIND_CHUNK_AUTO_TIMER;

    u32 dwType;
    size_t dwSize = 0;

    bool success = false;

    // m_last_pos is set on a strict "<", so a 1..7-byte tail passes it; the header read needs 8.
    if (m_last_pos != 0 && m_last_pos + 2 * sizeof(u32) <= (size_t)impl().length())
    {
        impl().seek(m_last_pos);
        dwType = r_u32();
        dwSize = r_u32();

        if ((dwType & (~CFS_CompressMark)) == ID)
        {
            success = true;
        }
    }

    if (!success)
    {
        rewind();
        while (impl().elapsed() >= static_cast<intptr_t>(sizeof(u32) * 2))
        {
            dwType = r_u32();
            dwSize = r_u32();
            if ((dwType & (~CFS_CompressMark)) == ID)
            {
                success = true;
                break;
            }
            if (static_cast<intptr_t>(dwSize) > impl().elapsed())
                break;
            impl().advance(dwSize);
        }

        if (!success)
        {
            m_last_pos = 0;
            return 0;
        }
    }

    if (static_cast<intptr_t>(dwSize) > impl().elapsed())
    {
        if (dwType & CFS_CompressMark)
        {
            m_last_pos = 0;
            return 0;
        }
        // Some mods' models end in a chunk that claims more than the file holds (the M82 of Revolution II: its motion
        // reference). What is there is good, and refusing the chunk left the model without its motions, which is fatal.
        dwSize = size_t(impl().elapsed());
    }
    if (bCompressed)
        *bCompressed = dwType & CFS_CompressMark;

    const size_t dwPos = impl().tell();
    if (dwPos + dwSize < impl().length())
    {
        m_last_pos = dwPos + dwSize;
    }
    else
    {
        m_last_pos = 0;
    }

    return dwSize;
}

#pragma warning(pop)

#endif // #ifndef FS_IMPL_H_INCLUDED
