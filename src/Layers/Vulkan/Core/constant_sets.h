// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which set of a draw a constant buffer lies in, and whether its offset is given as it is bound
// (docs/dead-air/vulkan-native/SHADERS.md, section 2).
#pragma once

#include "gvk_constants.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <iterator>
#include <string_view>

namespace gvk::impl
{
// The blocks all the stages of a draw share, in the order of their bindings in the shared set
// (shaders\r3\shared\frame_constants.h).
constexpr std::string_view kSharedBlocks[] = {"da_view", "da_frame"};
constexpr std::uint32_t kSharedBlockCount = std::uint32_t(std::size(kSharedBlocks));

// Its index, kSharedBlockCount for every other buffer.
constexpr std::uint32_t SharedBlock(std::string_view name)
{
    std::uint32_t block = 0;
    while (block < kSharedBlockCount && kSharedBlocks[block] != name)
        ++block;
    return block;
}

// One layout of each block is shared, that of the first shader which names it. The block of a shader with another layout
// (one that brings a header of its own) lies in the set of its stage, like any other buffer.
class SharedLayouts
{
    std::atomic<std::uint64_t> m_taken[kSharedBlockCount]{};

public:
    // layout: a hash of the members, never 0.
    bool Take(std::uint32_t block, std::uint64_t layout)
    {
        std::uint64_t taken = 0;
        return m_taken[block].compare_exchange_strong(taken, layout, std::memory_order_relaxed) || taken == layout;
    }
};

// How many buffers of a stage's set take their offsets as the set is bound, so that a pipeline of all the stages and the
// shared set asks for no more of them than the device has. The rest have the offset in the descriptor: a new range is a
// new set. bufferLimit: of a stage.
using DynamicShares = std::array<std::uint8_t, std::size_t(Stage::Count)>;

constexpr DynamicShares ShareDynamic(std::uint32_t deviceLimit, std::uint32_t bufferLimit)
{
    // The two stages of nearly every pipeline come first, the last five go round.
    constexpr Stage order[] = {Stage::VS, Stage::PS, Stage::VS, Stage::PS, Stage::DS, Stage::HS, Stage::VS, Stage::PS,
        Stage::DS, Stage::GS, Stage::VS, Stage::PS, Stage::DS, Stage::HS, Stage::GS};
    constexpr std::uint32_t stages = std::uint32_t(Stage::CS);

    DynamicShares shares{};
    // A dispatch has one set.
    shares[std::size_t(Stage::CS)] = std::uint8_t(std::min(deviceLimit, bufferLimit));
    std::uint32_t left = std::min(deviceLimit - std::min(deviceLimit, kSharedBlockCount), stages * bufferLimit);
    for (std::size_t i = 0; left; i = i + 1 < std::size(order) ? i + 1 : std::size(order) - stages)
    {
        std::uint8_t& share = shares[std::size_t(order[i])];
        if (share == bufferLimit)
            continue;
        ++share;
        --left;
    }
    return shares;
}
} // namespace gvk::impl
