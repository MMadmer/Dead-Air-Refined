#pragma once

// LZSS with adaptive Huffman codes: the chunks marked CFS_CompressMark. `*dest` is freed with xr_free.
void _compressLZ(u8** dest, size_t* dest_sz, const void* src, size_t src_sz);
// Unpacks no more than `most` bytes; false, and `*dest` as it was, when the bytes are no packed stream.
[[nodiscard]] bool _decompressLZ(u8** dest, size_t* dest_sz, const void* src, size_t src_sz, size_t most = size_t(-1));
