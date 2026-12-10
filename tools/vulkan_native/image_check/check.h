// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// image_check: proves the image library (xrVulkanImage) against DirectXTex and WIC. A development tool only.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <DirectXTex.h>

#include "gvk_image.h"

namespace check
{
// Collected results: counters per check and the differences found.
struct Report
{
    struct Counter
    {
        size_t compared = 0;
        size_t different = 0;   // not explained by a documented difference
        size_t known = 0;       // documented differences (a refusal of video formats and the like)
    };

    std::map<std::string, Counter> counters;
    std::map<std::string, size_t> formats;      // formats met in the DDS files, by name
    std::vector<std::string> differences;       // the first ones, one line each
    std::vector<std::string> notes;
    size_t suppressed = 0;
    bool verbose = false;

    void compared(const std::string& check, bool same, const std::string& detail = {});
    void known(const std::string& check, const std::string& detail);
    void note(const std::string& line);
};

// One DDS buffer to compare: a real file or a made one.
struct DdsCase
{
    std::string name;
    std::vector<uint8_t> data;
    bool real = false;
};

// DDS reader against LoadFromDDSMemory, under every option set.
void compare_dds(const DdsCase& item, Report& report);

// The made files: DirectXTex's own writer in every format and shape, the legacy headers by hand, damaged files.
std::vector<DdsCase> synthetic_corpus();

// The KTX2 reader against the DDS reader: a KTX2 file wrapped from a DDS file, then damaged and mutated copies.
void compare_ktx2(const std::string& name, const std::vector<uint8_t>& dds, const std::vector<uint8_t>& ktx,
    Report& report);
// Pixel services and writers against DirectXTex and WIC.
void check_pixels(Report& report);
void check_writers(Report& report);
void check_dds_writer(Report& report);

inline gvk::image::Format to_gvk(DXGI_FORMAT format) noexcept
{
    return static_cast<gvk::image::Format>(static_cast<uint32_t>(format));
}

inline DXGI_FORMAT to_dxgi(gvk::image::Format format) noexcept
{
    return static_cast<DXGI_FORMAT>(static_cast<uint32_t>(format));
}

// A deterministic generator for the test data.
struct Random
{
    uint64_t state;
    explicit Random(uint64_t seed) noexcept : state(seed * 0x9E3779B97F4A7C15ull + 1) {}
    uint32_t next() noexcept
    {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return static_cast<uint32_t>(state >> 16);
    }
    float unit() noexcept { return static_cast<float>(next() & 0xffffff) / 16777216.f; }
};
}  // namespace check
