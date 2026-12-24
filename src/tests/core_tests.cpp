// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The tasks and the containers of xrCore: loops within loops, waiting threads, and vectors and maps of a fixed size against their
// edges; and the libraries it loads by name.

#include "xrCommon/xr_fnv.h"
#include "xrCore/xrCore.h"
#include "xrCore/Containers/FixedMap.h"
#include "xrCore/FixedVector.h"
#include "xrCore/Platform/Library.h"
#include "xrCore/Text/PathParts.h"

#include "check.h"

#include <algorithm>
#include <map>
#include <ranges>
#include <span>

namespace
{
// Counts its living, so that a container that forgets or doubles one is seen.
struct Counted
{
    static inline s32 alive{};
    s32 value{};

    Counted() { ++alive; }
    explicit Counted(const s32 value) : value(value) { ++alive; }
    Counted(const Counted& other) : value(other.value) { ++alive; }
    Counted& operator=(const Counted&) = default;
    ~Counted() { --alive; }
};
} // namespace

TEST(core, a_fixed_map_gives_its_values_in_order)
{
    xr_fixed_map<u32, u32> map;
    RandomStream random(5);
    std::map<u32, u32> expected;
    for (u32 pass = 0; pass < 3; ++pass)
    {
        map.clear();
        expected.clear();
        for (u32 i = 0; i < 1000; ++i)
        {
            const u32 key = u32(random.randI(700));
            map.insert(key)->second = i;
            expected[key] = i;
        }
        xr_vector<u32> values;
        map.get_left_right(values);
        CHECK(std::ranges::equal(values, expected | std::views::values), "pass %u", pass);
        values.clear();
        map.get_right_left(values);
        CHECK(std::ranges::equal(values, expected | std::views::values | std::views::reverse), "pass %u", pass);
    }
}

TEST(core, a_short_vector_loses_the_element_it_is_told_to)
{
    svector<u32, 8> numbers;
    for (u32 i = 0; i < 8; ++i)
        numbers.push_back(i);
    numbers.erase(0u);
    numbers.erase(numbers.begin() + 3);
    numbers.erase(numbers.size() - 1);
    const u32 left[] = {1, 2, 3, 5, 6};
    CHECK(std::ranges::equal(numbers, left));
    u32 put = 9;
    numbers.insert(1, put);
    const u32 more[] = {1, 9, 2, 3, 5, 6};
    CHECK(std::ranges::equal(numbers, more));
}

TEST(core, a_short_vector_leaves_out_what_does_not_fit)
{
    struct
    {
        svector<u32, 4> numbers;
        u32 behind{7};
    } place;
    svector<u32, 4>& numbers = place.numbers;
    const u32 many[] = {1, 2, 3, 4, 5, 6};
    for (const u32 number : many)
        numbers.push_back(number);
    CHECK(std::ranges::equal(numbers, std::span(many, 4)));
    u32 put = 9;
    numbers.insert(1, put);
    CHECK(std::ranges::equal(numbers, std::span(many, 4)));
    numbers.assign(many + 1, 5);
    CHECK(std::ranges::equal(numbers, std::span(many + 1, 4)));
    numbers.resize(100);
    CHECK(numbers.size() == 4);
    numbers.pop_back();
    numbers.insert(3, put);
    CHECK(numbers.back() == 9);
    CHECK(place.behind == 7);
}

TEST(core, a_fixed_map_gives_back_all_it_made)
{
    {
        xr_fixed_map<u32, Counted> map;
        for (u32 key = 0; key < 100; ++key)
            map.insert(key * 37 % 101)->second.value = s32(key);
        CHECK(map.size() == 100);
    }
    CHECK(Counted::alive == 0, "%d are left", Counted::alive);
}

// Files hold these numbers: the keys of the grass, the plants and the cooked sounds, the sums of the compiled shaders.
TEST(core, a_hash_that_files_hold_is_the_one_all_others_write)
{
    static_assert(xr_fnv32({}) == 0x811c9dc5u && xr_fnv64({}) == 0xcbf29ce484222325ull);
    static_assert(xr_fnv32("a") == 0xe40c292cu && xr_fnv64("a") == 0xaf63dc4c8601ec8cull);
    static_assert(xr_fnv32("\xff") == 0x7a0b824eu && xr_fnv64("\xff") == 0xaf64724c8602eb6eull);
    static_assert(xr_fnv32("foobar") == 0xbf9cf968u && xr_fnv64("foobar") == 0x85944171f73967e8ull);
    static_assert(xr_fnv32("bar", xr_fnv32("foo")) == xr_fnv32("foobar"));
    static_assert(xr_fnv64("bar", xr_fnv64("foo")) == xr_fnv64("foobar"));

    constexpr u8 bytes[] = {'f', 'o', 'o', 'b', 'a', 'r'};
    CHECK(xr_fnv32_bytes(bytes, sizeof(bytes)) == xr_fnv32("foobar"));
    CHECK(xr_fnv64_bytes(bytes + 3, 3, xr_fnv64_bytes(bytes, 3)) == xr_fnv64("foobar"));
}

TEST(core, a_library_that_is_not_there_answers_nothing)
{
    const Platform::Library by_name("no_library_has_this_name.dll");
    const Platform::Library beside = Platform::Library::beside_program("no_library_has_this_name.dll");
    for (const Platform::Library* library : {&by_name, &beside})
    {
        CHECK(!*library);
        CHECK(!library->find<void (*)()>("main"));
        library->stay_loaded();
        bool asked{};
        const u32 redirected = library->redirect_calls("another.dll", [&](pcstr) -> void* {
            asked = true;
            return nullptr;
        });
        CHECK(!redirected && !asked);
    }
}

TEST(core, a_text_gives_its_values_one_after_another)
{
    float x = 0.f, y = 0.f, z = 9.f;
    CHECK(scan(" 1.5, -2e1 ,3", x, ',', y, " ,", z) == 3 && x == 1.5f && y == -20.f && z == 3.f);
    CHECK(scan("+4,.5f,7", x, ',', y, ',', z) == 2 && x == 4.f && y == .5f && z == 3.f, "it ends where it is another thing");
    CHECK(scan("", x) == 0 && scan("text", x) == 0 && scan("+-1", x) == 0 && x == 4.f);
    CHECK(scan("1e-99 1e99", x, y) == 2 && x == 0.f && std::isinf(y));

    s32 whole = 0;
    u32 bare = 0;
    u8 small_one = 0;
    CHECK(scan("-12:-1:0x1f", whole, ':', bare, ':', hex(small_one)) == 3 && whole == -12 && bare == u32(-1) && small_one == 0x1f);
    CHECK(scan("640x480 (60Hz)", whole, 'x', bare, " (", small_one, "Hz)") == 3 && whole == 640 && bare == 480 && small_one == 60);
    CHECK(scan("12", hex(whole)) == 1 && whole == 0x12);

    char word[8], name[4];
    CHECK(scan("  first,second third", until(",", word), ',', name, whole) == 2);
    CHECK(!strcmp(word, "  first") && !strcmp(name, "sec"), "a word is cut to its place: [%s]", name);
    CHECK(scan(",x", until(",", word)) == 0, "nothing is no word");
}

TEST(core, a_path_falls_into_its_parts)
{
    const PathParts whole("ui\\textures_descr\\a.b.xml");
    CHECK(whole.folder == "ui\\textures_descr\\" && whole.name == "a.b" && whole.extension == ".xml");
    const PathParts bare("folder.old/name");
    CHECK(bare.folder == "folder.old/" && bare.name == "name" && bare.extension.empty());
}
