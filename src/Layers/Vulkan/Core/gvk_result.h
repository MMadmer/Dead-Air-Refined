// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a call of the interface answers.
#pragma once

namespace gvk
{
enum class Result : int
{
    Ok,
    NotReady, // the card has not passed the query yet
    Occluded, // the window is minimised: nothing was shown

    // Every failure is below zero.
    Failed = -1,
    InvalidArgument = -2,
    InvalidCall = -3,
    NotImplemented = -4,
    Unsupported = -5,
    OutOfMemory = -6,
    StillDrawing = -7, // the memory is the card's yet, and the caller does not wait
    DeviceLost = -8,
};

[[nodiscard]] constexpr bool Succeeded(Result result) { return result >= Result::Ok; }
[[nodiscard]] constexpr bool Failed(Result result) { return result < Result::Ok; }

// In words, for a log.
[[nodiscard]] constexpr const char* Text(Result result)
{
    switch (result)
    {
    case Result::Ok: return "done";
    case Result::NotReady: return "not ready yet";
    case Result::Occluded: return "the window is minimised";
    case Result::Failed: return "the call failed";
    case Result::InvalidArgument: return "an invalid argument";
    case Result::InvalidCall: return "an invalid rendering command";
    case Result::NotImplemented: return "not implemented";
    case Result::Unsupported: return "not supported by the graphics driver";
    case Result::OutOfMemory: return "out of memory";
    case Result::StillDrawing: return "the GPU is still drawing";
    case Result::DeviceLost: return "the device was lost";
    }
    return "an unknown answer";
}
} // namespace gvk
