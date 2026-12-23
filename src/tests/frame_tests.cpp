// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"

#include "xrEngine/IdMarks.h"

#include "check.h"

#include <thread>

TEST(frame, id_marks_are_taken_once_and_in_order)
{
    IdMarks<0xffff> marks;
    for (const size_t id : {size_t(65534), size_t(0), size_t(64), size_t(63), size_t(700), size_t(64)})
        marks.mark(id);
    marks.unmark(700);

    xr_vector<size_t> taken;
    marks.take([&](const size_t id)
    {
        taken.push_back(id);
        if (id == 63)
            marks.mark(5);
    });
    CHECK(taken == xr_vector<size_t>({0, 63, 64, 65534}));

    // what was marked during a taking waits for the next one
    taken.clear();
    marks.take([&](const size_t id) { taken.push_back(id); });
    CHECK(taken == xr_vector<size_t>({5}));
}

TEST(frame, id_marks_of_many_threads_are_all_there)
{
    IdMarks<4096> marks;
    xr_vector<std::thread> threads;
    for (size_t first = 0; first < 4; ++first)
        threads.emplace_back([&marks, first]
        {
            for (size_t id = first; id < 4096; id += 3)
                marks.mark(id);
        });
    for (std::thread& thread : threads)
        thread.join();

    size_t expected = 0;
    bool ordered = true;
    marks.take([&](const size_t id) { ordered &= id == expected++; });
    CHECK(ordered && expected == 4096);
}
