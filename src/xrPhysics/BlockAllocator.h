#pragma once

// A list whose members stay where they are while it grows. Its memory is taken by blocks and kept when it is emptied.
template <class T, u32 block_size>
class CBlockAllocator
{
    xr_vector<T*> blocks;
    u32 blocks_in_use{};
    u32 last_block_size{block_size};

public:
    ~CBlockAllocator() { clear(); }

    T* add()
    {
        if (last_block_size == block_size)
        {
            if (blocks_in_use == blocks.size())
                blocks.push_back(xr_alloc<T>(block_size));
            ++blocks_in_use;
            last_block_size = 0;
        }
        return blocks[blocks_in_use - 1] + last_block_size++;
    }

    void empty()
    {
        blocks_in_use = 0;
        last_block_size = block_size;
    }

    void clear()
    {
        for (T*& block : blocks)
            xr_free(block);
        blocks.clear();
        empty();
    }
};
