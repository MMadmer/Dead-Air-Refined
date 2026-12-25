// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The threads of the content's transfers in the programs that take nothing of the engine: what installs and updates the game,
// and the tool that makes its updates (xrContentSync/Workers.h).
#include "xrContentSync/Workers.h"

#include <thread>
#include <vector>

std::shared_ptr<void> ContentSync::StartWorkers(const std::size_t count, const std::function<void()>& work)
{
    auto workers = std::make_shared<std::vector<std::jthread>>();
    workers->reserve(count);
    for (std::size_t index = 0; index < count; ++index)
        workers->emplace_back(work);
    return workers;
}
