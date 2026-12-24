// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

// What a task of the scheduler (TaskManager.hpp) is known by. It may be kept for as long as anybody likes: the slot of a
// finished task is used again under another generation, so a handle never comes to mean another task. An empty one is
// finished, like that of a task that is done.
struct TaskHandle
{
    u32 slot{};
    u32 generation{};

    explicit operator bool() const noexcept { return generation != 0; }
    bool operator==(const TaskHandle&) const = default;
};

// What has to be finished before a task begins, in either lane. More of them than fit are the children of one task.
struct After
{
    static constexpr u32 MOST = 3;
    TaskHandle tasks[MOST]{};
};

enum class JobPriority : u8
{
    High,   // somebody waits for it or loses by its delay: it begins however much else is at work
    Normal,
    Low,    // may be late by minutes, and what has not begun when the game ends is left undone
};
constexpr size_t JOB_PRIORITIES = 3;
