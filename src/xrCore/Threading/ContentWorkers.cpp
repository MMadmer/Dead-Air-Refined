// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The threads of the content's transfers, where the engine does them (xrContentSync/Workers.h).
#include "stdafx.h"

#include "OwnThread.h"

#include "xrContentSync/Workers.h"

#include <vector>

std::shared_ptr<void> ContentSync::StartWorkers(const std::size_t count, const std::function<void()>& work)
{
    auto workers = std::make_shared<std::vector<Threading::OwnThread>>();
    workers->reserve(count);
    for (std::size_t index = 0; index < count; ++index)
        workers->emplace_back("Content transfer", work);
    return workers;
}
