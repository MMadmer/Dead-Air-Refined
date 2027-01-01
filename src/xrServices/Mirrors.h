// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// One file that several addresses serve, from the first of them that gives it. An address that keeps silent costs a short head
// start, not its whole timeout: the next one is asked beside it.

#include <chrono>
#include <functional>
#include <optional>
#include <stop_token>

namespace Mirrors
{
struct Pace
{
    // The silence after which the next address is asked as well.
    std::chrono::milliseconds head{2000};
    // The silence after which an address is given up, however many machines stand behind its name.
    std::chrono::milliseconds patience{20000};
};

// Asks the address `index` and returns true when it gave the file. `heard` is called with every sign of life from it; a stop means
// that nobody waits for it any more. Called on a thread of its own, one for each address.
using Ask = std::function<bool(size_t index, const std::function<void()>& heard, const std::stop_token& stop)>;

// The address whose file came first, in the order they are to be asked; none when no address gives it. Nothing of what was asked
// goes on after the return.
std::optional<size_t> First(size_t count, const Ask& ask, const std::stop_token& cancel, const Pace& pace = {});
} // namespace Mirrors
