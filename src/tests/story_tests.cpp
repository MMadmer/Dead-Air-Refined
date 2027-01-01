// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the simulation remembers of a story: the infos somebody knows, the news the player got, whose an id
// is, and how often a task is asked whether it is over.
#include "xrCore/xrCore.h"

#include "Common/object_broker.h"
#include "xrGame/alife/game_news.h"
#include "xrGame/base/known_infos.h"
#include "xrGame/base/object_ids.h"
#include "xrGame/base/task_round.h"

#include "check.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <memory>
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
// Asks `questions` that cost `cost_us` each for `frames` of `frame_ms` and holds what a frame asks to be the ones whose
// turn it is. The longest one waited, in milliseconds.
u32 LongestWait(const size_t questions, const s64 cost_us, const u32 frame_ms, const int frames)
{
    TaskRound round;
    std::vector<u32> asked_at(questions, 0);
    u32 now = 0, longest = 0;
    size_t next = 0;
    const size_t round_frames = std::max(1u, g_task_round->longest_wait / frame_ms);
    const size_t least = (questions + round_frames - 1) / round_frames;
    for (int frame = 0; frame < frames; ++frame)
    {
        now += frame_ms;
        s64 spent = 0;
        std::vector<size_t> turns;
        round.BeginFrame(questions, frame_ms);
        for (size_t place = 0; place < questions; ++place)
        {
            if (!round.Takes(place, [&] { return spent; }))
                continue;
            // `next` and those after it, round the end of the list; the frame meets the ones past the end first
            turns.push_back((place + questions - next) % questions);
            longest = std::max(longest, now - asked_at[place]);
            asked_at[place] = now;
            spent += cost_us;
        }
        round.EndFrame();
        const size_t asked = turns.size();
        std::ranges::sort(turns);
        CHECK(asked > 0 && turns.back() == asked - 1, "%zu asked from %zu, and some are passed over", asked, next);
        next = (next + asked) % questions;
        // no more than the budget and the question that crossed it, unless the round would take too long
        CHECK(asked <= std::max<size_t>(least, size_t(g_task_round->budget / cost_us) + 1) || asked == questions);
    }
    return longest;
}
} // namespace

TEST(story, a_round_of_questions_asks_everybody_in_time)
{
    // what fits a frame is asked in every one
    CHECK(LongestWait(20, 2, 10, 100) == 10);
    // what does not is asked within the round
    for (const u32 frame_ms : {4u, 8u, 16u, 33u, 120u})
    {
        for (const s64 cost_us : {5, 60, 400, 3000})
        {
            for (const size_t questions : {1u, 7u, 45u, 300u})
            {
                const u32 wait = LongestWait(questions, cost_us, frame_ms, 400);
                CHECK(wait <= std::max(g_task_round->longest_wait, frame_ms), "%zu questions of %lld us in frames of %u ms: %u ms",
                    questions, static_cast<long long>(cost_us), frame_ms, wait);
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
                asked.push_back(place), spent += g_task_round->budget + 1;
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

namespace
{
GAME_NEWS_DATA News(const u64 time)
{
    GAME_NEWS_DATA news;
    news.news_text = "text";
    news.receive_time = time;
    return news;
}
} // namespace

// The log never grows past its limit, keeps the newest, and an entry is found by its number until it is forgotten.
TEST(story, the_news_keep_their_numbers)
{
    NewsLog log;
    for (u32 i = 0; i < 5000; ++i)
    {
        log.Add(News(i));
        CHECK(log.Size() <= g_news_log->kept + g_news_log->spare &&
            log.Size() >= std::min<size_t>(i + 1, g_news_log->kept));
        CHECK(log.End() == i + 1 && log.End() - log.First() == log.Size());
    }
    for (u32 number = 0; number < 5001; ++number)
    {
        const GAME_NEWS_DATA* news = log.Find(number);
        CHECK(!!news == (number >= log.First() && number < log.End()));
        CHECK(!news || news->receive_time == number);
    }

    log.Trim();
    CHECK(log.Size() == g_news_log->kept && log.End() == 5000 && log.Trim() == 0);
    log.Clear();
    CHECK(log.Size() == 0 && !log.Find(4999));
    log.Add(News(7));
    CHECK(log.First() == 5000 && log.Find(5000)->receive_time == 7);
}

// In a save the log is the list of its entries, as it always was.
TEST(story, the_news_are_saved_as_a_list)
{
    NewsLog log;
    xr_vector<GAME_NEWS_DATA> list;
    for (u32 i = 0; i < 40; ++i)
    {
        log.Add(News(i));
        list.push_back(News(i));
    }
    CMemoryWriter of_log, of_list;
    log.save(of_log);
    save_data(list, of_list);
    CHECK(of_log.size() == of_list.size() && !memcmp(of_log.pointer(), of_list.pointer(), of_log.size()));

    IReader reader(of_log.pointer(), of_log.size());
    NewsLog loaded;
    loaded.Add(News(99));
    loaded.load(reader);
    CHECK(loaded.Size() == 40 && !loaded.Find(0) && loaded.Find(1)->receive_time == 0 && reader.eof());
}

// A new game counts its objects from 0, and an id that was given back waits for all the others.
TEST(story, an_id_given_back_is_handed_out_last)
{
    const auto ids = std::make_unique<ObjectIds>();
    CHECK(ids->FreeCount() == 0xffff && ids->GivenBack(10).empty());
    CHECK(ids->Take(0) && !ids->Take(0));
    for (u16 id = 1; id < 100; ++id)
        CHECK(ids->Take() == id);

    ids->GiveBack(50);
    ids->GiveBack(7);
    CHECK(ids->GivenBack(10) == xr_vector<u16>({50, 7}) && ids->GivenBack(1) == xr_vector<u16>({7}));
    // what goes offline gives its id back and takes it again
    CHECK(ids->Take(50) && ids->GivenBack(10) == xr_vector<u16>({7}));
    ids->GiveBack(50);

    for (u32 id = 100; id < 0xffff; ++id)
        CHECK(ids->Take() == id);
    CHECK(ids->FreeCount() == 2 && ids->Take() == 7 && ids->Take() == 50);
    CHECK(ids->Take() == ObjectIds::Invalid && ids->FreeCount() == 0 && !ids->Take(ObjectIds::Invalid));
    ids->GiveBack(3);
    CHECK(ids->GivenBack(10) == xr_vector<u16>({3}) && ids->Take() == 3);
}

// After a load the ids that were given back before the save are still the last.
TEST(story, ids_wait_through_a_save)
{
    const auto ids = std::make_unique<ObjectIds>();
    std::vector<u16> taken;
    tests::Random random{5};
    for (int i = 0; i < 3000; ++i)
        taken.push_back(ids->Take());
    for (int i = 0; i < 1000; ++i)
    {
        const size_t place = random.below(u32(taken.size()));
        ids->GiveBack(taken[place]);
        taken.erase(taken.begin() + place);
        if (i % 3 == 0)
            taken.push_back(ids->Take());
    }
    const xr_vector<u16> kept = ids->GivenBack(500);
    CHECK(kept.size() == 500);

    ids->Reset();
    for (const u16 id : taken)
        CHECK(ids->Take(id));
    ids->HandOutLast(kept);
    CHECK(ids->GivenBack(4096) == kept && ids->FreeCount() == 0xffff - taken.size());
    u32 previous = 0;
    for (size_t others = ids->FreeCount() - kept.size(); others; --others)
    {
        const u16 id = ids->Take();
        CHECK(id >= previous && std::find(kept.begin(), kept.end(), id) == kept.end());
        previous = id;
    }
    for (const u16 id : kept)
        CHECK(ids->Take() == id);
}

TEST(story_bench, ids)
{
    const auto ids = std::make_unique<ObjectIds>();
    for (int i = 0; i < 20000; ++i)
        ids->Take();
    const tests::Stopwatch watch;
    u32 sum = 0;
    for (int i = 0; i < 1000000; ++i)
    {
        const u16 id = ids->Take();
        sum += id;
        ids->GiveBack(id);
    }
    std::printf("    an id taken and given back: %.1f ns\n", watch.ms());
    CHECK(sum);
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
