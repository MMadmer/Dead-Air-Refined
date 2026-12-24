// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the simulation remembers of a story: the infos somebody knows.
#include "xrCore/xrCore.h"

#include "xrGame/known_infos.h"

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
