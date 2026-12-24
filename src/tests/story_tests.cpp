// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the simulation remembers of a story: the infos somebody knows, and how often a task is asked whether it is over.
#include "xrCore/xrCore.h"

#include "xrGame/known_infos.h"
#include "xrGame/task_round.h"

#include "check.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

namespace
{
std::string Written(ISerializable& thing)
{
    CMemoryWriter writer;
    thing.save(writer);
    return {reinterpret_cast<const char*>(writer.pointer()), writer.size()};
}

void AppendRaw(std::string& text, const void* data, const size_t size) { text.append(static_cast<const char*>(data), size); }
} // namespace

// The infos against a list that is searched from its beginning: the same answers and the same order, whatever comes and goes.
TEST(story, infos_keep_the_order_they_came_in)
{
    tests::Random random;
    std::vector<std::string> names;
    for (int i = 0; i < 300; ++i)
        names.push_back("story_info_" + std::to_string(i));

    KnownInfos infos;
    std::vector<std::string> expected;
    for (int step = 0; step < 5000; ++step)
    {
        const std::string& name = names[random.below(unsigned(names.size()))];
        const auto known = std::find(expected.begin(), expected.end(), name);
        const u32 revision = infos.Revision();
        const bool removes = random.below(3) == 0;
        if (removes)
        {
            CHECK(infos.Remove(name.c_str()) == (known != expected.end()));
            CHECK((infos.Revision() != revision) == (known != expected.end()));
            if (known != expected.end())
                expected.erase(known);
        }
        else
        {
            CHECK(infos.Add(name.c_str()) == (known == expected.end()));
            CHECK((infos.Revision() != revision) == (known == expected.end()));
            if (known == expected.end())
                expected.push_back(name);
        }
        CHECK(infos.Has(name.c_str()) == !removes);
        CHECK(infos.Size() == expected.size());
    }
    CHECK(std::equal(infos.begin(), infos.end(), expected.begin(), expected.end(),
        [](const shared_str& info, const std::string& name) { return name == info.c_str(); }));

    // the list names itself
    CHECK(infos.Remove(infos[0]) && infos.Size() + 1 == expected.size());
}

// A save holds the number of the infos and their names, as it did when they were a plain list, and one read twice is one.
TEST(story, infos_are_saved_as_a_list_of_names)
{
    KnownInfos infos;
    std::string bytes;
    const u32 count = 4;
    AppendRaw(bytes, &count, sizeof(count));
    for (const char* name : {"story_first", "story_second", "story_first", "story_third"})
        bytes.append(name).push_back('\0');

    IReader reader(bytes.data(), bytes.size());
    infos.load(reader);
    CHECK(reader.eof() && infos.Size() == 3 && infos[2] == "story_third");

    std::string expected;
    const u32 kept = 3;
    AppendRaw(expected, &kept, sizeof(kept));
    for (const char* name : {"story_first", "story_second", "story_third"})
        expected.append(name).push_back('\0');
    CHECK(Written(infos) == expected);

    CHECK(infos.Remove("story_first") && !infos.Has("story_first"));
}

// A script asks for names nobody has written down: they are no infos, and the pool of strings does not grow by them.
TEST(story, a_question_leaves_no_string_behind)
{
    KnownInfos infos;
    infos.Add("story_known");
    CHECK(infos.Has("story_known") && !infos.Has(static_cast<pcstr>(nullptr)) && !infos.Has(shared_str{}));

    const char* unheard = "story_nobody_ever_wrote_this_down";
    CHECK(!infos.Has(unheard) && !shared_str::Known(unheard));
    const shared_str written = unheard;
    CHECK(shared_str::Known(unheard) == written && !infos.Has(unheard));
}

namespace
{
// Asks `questions` that cost `cost_us` each for `frames` of `frame_ms`: the places in the order they were asked, and the
// longest one waited in milliseconds.
u32 LongestWait(const size_t questions, const s64 cost_us, const u32 frame_ms, const int frames)
{
    TaskRound round;
    std::vector<u32> asked_at(questions, 0);
    u32 now = 0, longest = 0;
    size_t expected = 0;
    for (int frame = 0; frame < frames; ++frame)
    {
        now += frame_ms;
        s64 spent = 0;
        size_t asked = 0;
        round.BeginFrame(questions, frame_ms);
        for (size_t place = 0; place < questions; ++place)
        {
            if (!round.Takes(place, [&] { return spent; }))
                continue;
            CHECK(place == expected, "place %zu instead of %zu", place, expected);
            expected = (place + 1) % questions;
            longest = std::max(longest, now - asked_at[place]);
            asked_at[place] = now;
            spent += cost_us;
            ++asked;
        }
        round.EndFrame();
        CHECK(asked > 0);
        // no more than the budget and the question that crossed it, unless the round would take too long
        const size_t least = (questions * frame_ms + TaskRound::LongestMs - 1) / TaskRound::LongestMs;
        CHECK(asked <= std::max<size_t>(least, size_t(TaskRound::BudgetUs / cost_us) + 1) || asked == questions);
    }
    return longest;
}
} // namespace

TEST(story, a_round_of_questions_asks_everybody_in_time)
{
    // what fits a frame is asked in every one
    CHECK(LongestWait(20, 2, 10, 100) == 10);
    // what does not is asked within the round and the frame it ends in
    for (const u32 frame_ms : {4u, 8u, 16u, 33u, 120u})
    {
        for (const s64 cost_us : {5, 60, 400, 3000})
        {
            for (const size_t questions : {1u, 7u, 45u, 300u})
            {
                const u32 wait = LongestWait(questions, cost_us, frame_ms, 400);
                CHECK(wait <= TaskRound::LongestMs + 2 * frame_ms, "%zu questions of %lld us in frames of %u ms: %u ms", questions,
                    static_cast<long long>(cost_us), frame_ms, wait);
            }
        }
    }
}

// A list that changed goes on where it was told to, and one that became shorter begins again.
TEST(story, a_round_goes_on_where_it_stopped)
{
    TaskRound round;
    const auto frame = [&round](const size_t questions) {
        std::vector<size_t> asked;
        s64 spent = 0;
        round.BeginFrame(questions, 10);
        for (size_t place = 0; place < questions; ++place)
        {
            if (round.Takes(place, [&] { return spent; }))
                asked.push_back(place), spent += TaskRound::BudgetUs + 1;
        }
        round.EndFrame();
        return asked;
    };
    CHECK(frame(3) == std::vector<size_t>{0} && round.Next() == 1);
    round.GoOnAt(2);
    CHECK(frame(4) == std::vector<size_t>{2} && round.Next() == 3);
    CHECK(frame(2) == std::vector<size_t>{0} && round.Next() == 1);
    CHECK(frame(2) == std::vector<size_t>{1} && round.Next() == 0);
}

TEST(story_bench, has_info)
{
    std::vector<std::string> names;
    KnownInfos infos;
    for (int i = 0; i < 6000; ++i)
    {
        names.push_back("story_bench_info_" + std::to_string(i));
        if (i % 2)
            infos.Add(names.back().c_str());
    }
    size_t found = 0;
    constexpr int Rounds = 100;
    const tests::Stopwatch watch;
    for (int round = 0; round < Rounds; ++round)
    {
        for (const std::string& name : names)
            found += infos.Has(name.c_str());
    }
    std::printf("    has_info: %.1f ns a question, %zu infos known\n", watch.ms() * 1e6 / double(Rounds * names.size()), infos.Size());
    CHECK(found == size_t(Rounds) * infos.Size());
}
