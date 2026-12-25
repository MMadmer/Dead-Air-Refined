// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

// The colour and the alpha of what was drawn twice, over black and over white (da_ui_picture.cpp).

#include <cstdint>

#include "xrCore/Simd/Kernels.h"

namespace xray::render
{
struct PictureKernels
{
    // Over black a pixel is c * a, over white c * a + 1 - a: the difference is the alpha's complement. Four bytes a pixel,
    // red first.
    void (*part)(const std::uint32_t* black, const std::uint32_t* white, std::uint32_t* out, std::uint32_t count);
};
} // namespace xray::render

XR_KERNELS(xray::render::PictureKernels, pictures)
