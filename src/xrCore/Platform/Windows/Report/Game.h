// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Debug/Report/Report.h"

#include <windows.h>

namespace Report
{
struct Game
{
    HANDLE process;

    explicit Game(const HANDLE inherited) : process(inherited) {}
    ~Game() { CloseHandle(process); }
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;
};

// What stands in Question::failure.
struct Failure
{
    EXCEPTION_RECORD exception;
    CONTEXT registers;
};
static_assert(sizeof(Failure) <= sizeof(Question::failure));

inline Failure& failure_of(Question& question) { return reinterpret_cast<Failure&>(question.failure); }
inline const Failure& failure_of(const Question& question) { return reinterpret_cast<const Failure&>(question.failure); }
} // namespace Report
