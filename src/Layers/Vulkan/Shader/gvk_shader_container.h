// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The layout of container v2 (docs/dead-air/vulkan-native/SHADERS.md section 4). Every value is a little-endian
// 32-bit word; every section starts on a 4-byte boundary and lies inside the container.
//
//   ContainerHeader            48 bytes
//   entry point                entryBytes (UTF-8, zero-terminated), padded to 4
//   reflection block           reflectionBytes, a sequence of words and strings (a word with the length, the bytes,
//                              padding to 4) in the order WriteContainer writes them
//   SPIR-V                     spirvBytes, a whole number of words
//
// The checksum (FNV-1a, 32 bits) covers every byte after the header.
#pragma once

#include "gvk_shader.h"

namespace gvk::shader
{
struct ContainerHeader
{
    uint32_t magic = kContainerMagic;
    uint32_t version = kContainerVersion;
    uint32_t headerBytes = sizeof(ContainerHeader);
    uint32_t totalBytes = 0;
    uint32_t stage = 0; // Stage
    uint32_t entryOffset = 0;
    uint32_t entryBytes = 0;
    uint32_t reflectionOffset = 0;
    uint32_t reflectionBytes = 0;
    uint32_t spirvOffset = 0;
    uint32_t spirvBytes = 0;
    uint32_t checksum = 0;
};
static_assert(sizeof(ContainerHeader) == 48);

// FNV-1a over `size` bytes, continuing from `hash`.
uint32_t ContainerChecksum(const void* bytes, size_t size, uint32_t hash = 2166136261u);
// The checksum of a whole container: the header with its checksum field as zero, then every byte after it.
uint32_t ContainerChecksum(const ContainerHeader& header, const uint8_t* container, size_t size);
} // namespace gvk::shader
