# Zstandard 1.5.7, decoder (vendored subset)

Unpacks the records of an update pack (`docs/dead-air/AUTO_UPDATE.md`, "The update pack") and of a bundle's pack
(`docs/dead-air/CONTENT_BUNDLES.md`). The packing side is a release tool and uses the `zstandard` package of Python
(`tools/package/update_pack.py`): the compressor is not here and does not ship.

| | |
| --- | --- |
| Version | 1.5.7 (`ZSTD_VERSION_*` of `zstd.h`), https://github.com/facebook/zstd |
| Licence | `LICENSE` (BSD, one of the two the authors offer) |

## What was taken

`common/` and `decompress/` of the package's `lib/`, `zstd.h`, `zstd_errors.h` and `LICENSE`, without changes. Not
taken: the compressor, the dictionary builder, the formats before 1.0 (`ZSTD_LEGACY_SUPPORT=0`) and the assembly of
the Huffman decoder, which the Microsoft compiler does not build (`ZSTD_DISABLE_ASM=1`).

`common/xxhash.h`, which the decoder brings with it, is also the hash of the store of cooked data
(`src/xrAssets/Cooked.cpp`).

The updater links a second build of the same files, with the static runtime (`cmake/XRay.Alone.cmake`).
