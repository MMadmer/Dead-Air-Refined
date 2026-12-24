# The decoder of Zstandard: what the updates and the content are unpacked with, and the hash it brings with it (README.md).
add_library(zstd_decoder STATIC EXCLUDE_FROM_ALL
    common/debug.c
    common/entropy_common.c
    common/error_private.c
    common/fse_decompress.c
    common/xxhash.c
    common/zstd_common.c
    decompress/huf_decompress.c
    decompress/zstd_ddict.c
    decompress/zstd_decompress.c
    decompress/zstd_decompress_block.c
)

target_compile_definitions(zstd_decoder PRIVATE
    ZSTD_DISABLE_ASM=1
    ZSTD_LEGACY_SUPPORT=0
    XXH_NAMESPACE=ZSTD_
    _CRT_SECURE_NO_WARNINGS
)

target_include_directories(zstd_decoder SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

set_target_properties(zstd_decoder PROPERTIES FOLDER "Externals")
