// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The threads the core is lent. It asks for them only where many decide at one moment.
#pragma once

#include <cstddef>

namespace life
{
class Team
{
public:
    virtual ~Team() = default;

    // Calls `run` for every index below `count` and returns when all are done.
    template <typename Function>
    void each(const size_t count, const Function& run)
    {
        go(count, &run,
            [](const void* context, const size_t index) { (*static_cast<const Function*>(context))(index); });
    }

protected:
    using Run = void(const void* context, size_t index);
    virtual void go(size_t count, const void* context, Run* run) = 0;
};

// This thread alone.
class Alone final : public Team
{
    void go(const size_t count, const void* context, Run* run) override
    {
        for (size_t i = 0; i < count; ++i)
            run(context, i);
    }
};
} // namespace life
