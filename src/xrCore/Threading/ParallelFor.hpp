// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "TaskManager.hpp"
#include "xrCore/Prof.h"

#include <iterator>
#include <type_traits>

// A range of indices or iterators and how much of it one call takes.
template <typename T>
class TaskRange
{
    T m_begin{};
    T m_end{};
    size_t m_grain{ 1 };

public:
    TaskRange() = default;
    // Without a grain a thread gets two parts: what one is late with, the others finish.
    TaskRange(T begin, T end) : m_begin(begin), m_end(end)
    {
        const size_t parts = TaskScheduler ? TaskScheduler->GetWorkersCount() * 2 : 1;
        m_grain = std::max<size_t>((size() + parts - 1) / parts, 1);
    }
    TaskRange(T begin, T end, size_t grain) : m_begin(begin), m_end(end), m_grain(std::max<size_t>(grain, 1)) {}

    [[nodiscard]] T begin() const noexcept { return m_begin; }
    [[nodiscard]] T end() const noexcept { return m_end; }
    [[nodiscard]] size_t grain() const noexcept { return m_grain; }
    [[nodiscard]] bool empty() const noexcept { return m_begin == m_end; }

    [[nodiscard]] size_t size() const noexcept
    {
        if constexpr (std::is_arithmetic_v<T>)
            return size_t(m_end - m_begin);
        else
            return size_t(std::distance(m_begin, m_end));
    }

    [[nodiscard]] TaskRange part(const size_t index) const
    {
        const size_t first = index * m_grain;
        const size_t last = std::min(first + m_grain, size());
        if constexpr (std::is_arithmetic_v<T>)
            return { T(m_begin + first), T(m_begin + last), m_grain };
        else
            return { std::next(m_begin, first), std::next(m_begin, last), m_grain };
    }
};

// Calls `function` with parts of the range, on this thread and the free ones of its lane (TaskManager.hpp), and returns
// when the whole range is done.
template <typename T, typename Function>
void xr_parallel_for(const pcstr name, const TaskRange<T>& range, const Function& function)
{
    const size_t parts = (range.size() + range.grain() - 1) / range.grain();
    if (parts <= 1 || !TaskScheduler)
    {
        const Prof::Zone zone(name);
        function(range);
        return;
    }
    TaskScheduler->ForEachIndex(name, parts, [&](const size_t index) { function(range.part(index)); });
}

template <typename Range, typename Function>
void xr_parallel_for_each(const pcstr name, Range& range, const Function& function)
{
    using Iterator = decltype(std::begin(range));
    xr_parallel_for(name, TaskRange<Iterator>(std::begin(range), std::end(range)), [&](const TaskRange<Iterator>& part) {
        for (auto&& it : part)
            function(it);
    });
}
