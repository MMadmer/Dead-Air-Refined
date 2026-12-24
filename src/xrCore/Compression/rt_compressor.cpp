#include "stdafx.h"

#include "rt_compressor_prefix.h"

#include "lzo/lzo1x.h"
#include "lzo1x_decompress_safe_fast.inl"

void rtc_initialize()
{
    const int result = lzo_init();
    R_ASSERT2(result == LZO_E_OK, "The LZO library does not fit this build");
}
u32 rtc_csize(u32 in)
{
    VERIFY(in);
    return in + in / 64 + 16 + 3;
}

size_t rtc_compress(void* dst, size_t dst_len, const void* src, size_t src_len)
{
    lzo_uint out_size = dst_len;
    const auto work_memory = std::make_unique_for_overwrite<lzo_align_t[]>(LZO1X_1_MEM_COMPRESS / sizeof(lzo_align_t) + 1);
    const int r =
        lzo1x_1_compress((const lzo_byte*)src, (lzo_uint)src_len, (lzo_byte*)dst, &out_size, work_memory.get());
    // On failure LZO leaves out_size partially written and the caller would trust that length -
    // corrupt bytes flowing into a save or a packet without a word. Decompression already answers
    // 0 on failure; compression is a genuine fault and says so.
    if (r != LZO_E_OK)
    {
        string32 code;
        R_ASSERT3(false, "LZO compression failed, code", xr_itoa(r, code, 10));
    }
    return out_size;
}
size_t rtc_decompress(void* dst, size_t dst_len, const void* src, size_t src_len)
{
    lzo_uint out_size = dst_len;
    const int result = xr_lzo::decompress_safe((const lzo_byte*)src, (lzo_uint)src_len, (lzo_byte*)dst, &out_size);
    return result == LZO_E_OK && out_size == dst_len ? out_size : 0;
}
size_t rtc_decompress_prefix(void* dst, size_t dst_len, const void* src, size_t src_len)
{
    lzo_uint out_size = dst_len;
    const int result = xr_lzo::decompress_prefix((const lzo_byte*)src, (lzo_uint)src_len, (lzo_byte*)dst, &out_size);
    return result == LZO_E_OK ? out_size : 0;
}
