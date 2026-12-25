// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The threads that wait on the connections of a transfer. This library makes none: the program that uses it gives them - the
// engine and its tests in xrCore/Threading/ContentWorkers.cpp, the programs that take nothing of the engine in
// packaging/dead-air-x64/installer/Workers.cpp.
#pragma once

#include <cstddef>
#include <functional>
#include <memory>

namespace ContentSync
{
// Runs `work` on `count` threads at once. Whoever lets the answer go waits for all of them.
[[nodiscard]] std::shared_ptr<void> StartWorkers(std::size_t count, const std::function<void()>& work);
} // namespace ContentSync
