// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The drawing list of the interface (Render/ui_draw_list.h) and the texts it shows: runs join only where the picture stays the
// same, a text is read in its encoding, a key has its sign.

#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Render/ui_draw_list.h"
#include "xrEngine/pure.h"
#include "xrLocalization/TextSigns.h"
#include "xrLocalization/StringTable.h"
#include "xrLocalization/TextMarks.h"
#include "xrEngine/xr_level_controller.h"

#include "check.h"

#include <chrono>
#include <random>

using xray::render::UIDrawList;

namespace
{
constexpr int shader_a = 1, shader_b = 2;

UIDrawList::Key key(const int& shader) { return {.shader = &shader}; }

xr_vector<u16> characters(std::string_view text, bool utf8)
{
    xr_vector<u16> read;
    TextSign sign;
    for (TextSigns signs(text, utf8); signs.Next(sign);)
        read.push_back(sign.code);
    return read;
}
} // namespace

TEST(ui, things_of_one_shader_share_a_run_over_what_they_do_not_cover)
{
    UIDrawList list;
    CHECK(list.Add(key(shader_a), {0, 0, 10, 10}, 0, 4) == 0);
    CHECK(list.Add(key(shader_b), {20, 0, 30, 10}, 0, 4) == 1);
    // Beside the thing of the other shader: moved under it.
    CHECK(list.Add(key(shader_a), {30, 0, 40, 10}, 4, 4) == 0);
    // Over it: drawn after it.
    CHECK(list.Add(key(shader_a), {25, 5, 35, 15}, 8, 4) == 2);
    CHECK(list.Runs().size() == 3);
    CHECK(list.Runs()[0].count == 8);

    const auto& run = list.Runs()[0];
    CHECK(list.At(run.first).first == 0);
    CHECK(list.At(list.At(run.first).next).first == 4);
    CHECK(list.At(run.last).next == UIDrawList::End);
}

TEST(ui, nothing_joins_past_what_covers_the_target)
{
    UIDrawList list;
    list.Add(key(shader_a), {0, 0, 10, 10}, 0, 4);
    list.Add(key(shader_b), UIDrawList::Bounds::all(), 0, 4);
    CHECK(list.Add(key(shader_a), {500, 500, 510, 510}, 4, 4) == 2);
}

TEST(ui, a_run_has_one_scissor_and_a_thing_alone_none_beside_it)
{
    UIDrawList list;
    UIDrawList::Key clipped = key(shader_a);
    clipped.clipped = true;
    clipped.scissor = {{0, 0}, {100, 100}};
    list.Add(key(shader_a), {0, 0, 10, 10}, 0, 4);
    CHECK(list.Add(clipped, {20, 0, 30, 10}, 4, 4) == 1);
    CHECK(list.Add(clipped, {40, 0, 50, 10}, 8, 4) == 1);
    clipped.scissor.rb.x = 90;
    CHECK(list.Add(clipped, {60, 0, 70, 10}, 12, 4) == 2);

    UIDrawList::Key alone = key(shader_a);
    alone.alone = 1;
    CHECK(list.Add(alone, {200, 0, 210, 10}, 16, 4) == 3);
    CHECK(list.Add(alone, {220, 0, 230, 10}, 20, 4) == 4);
}

TEST(ui, the_runs_paint_the_picture_of_the_order_things_were_drawn_in)
{
    constexpr int side = 80, things = 150;
    struct Thing
    {
        int x, y, width, height;
    };
    std::mt19937 random(7);
    UIDrawList list;
    xr_vector<Thing> drawn(things);
    for (int round = 0; round < 200; ++round)
    {
        // Small things and things wider than the tiles of the list, a part of them past the edges of the screen.
        const float scale = round % 2 ? 61.f : 7.f, shift = round % 2 ? -500.f : 0.f;
        static constexpr int shaders[]{1, 2, 3, 4, 5, 6};
        list.Clear();
        for (int i = 0; i < things; ++i)
        {
            const Thing t{int(random() % 60), int(random() % 60), int(1 + random() % 12), int(1 + random() % 12)};
            drawn[i] = t;
            list.Add(key(shaders[random() % std::size(shaders)]),
                {t.x * scale + shift, t.y * scale + shift, (t.x + t.width) * scale + shift,
                    (t.y + t.height) * scale + shift}, i, 1);
        }

        xr_vector<int> in_order(side * side, -1), in_runs(side * side, -1);
        const auto paint = [&drawn](xr_vector<int>& picture, int i)
        {
            for (int y = drawn[i].y; y < drawn[i].y + drawn[i].height; ++y)
                for (int x = drawn[i].x; x < drawn[i].x + drawn[i].width; ++x)
                    picture[y * side + x] = i;
        };
        for (int i = 0; i < things; ++i)
            paint(in_order, i);
        int painted = 0;
        for (const auto& run : list.Runs())
            for (u32 p = run.first; p != UIDrawList::End; p = list.At(p).next, ++painted)
                paint(in_runs, int(list.At(p).first));
        CHECK(painted == things);
        CHECK(in_order == in_runs, "round %d", round);
    }
}

TEST(ui_bench, four_hundred_cells_of_an_inventory)
{
    static constexpr int shaders[]{1, 2, 3}; // the frame, the item, the text
    constexpr int frames = 1000;
    UIDrawList list;
    const auto start = std::chrono::steady_clock::now();
    for (int frame = 0; frame < frames; ++frame)
    {
        list.Clear();
        for (int cell = 0; cell < 400; ++cell)
        {
            const float x = float(cell % 20 * 50), y = float(cell / 20 * 50);
            for (const int& shader : shaders)
                list.Add(key(shader), {x + 1, y + 1, x + 49, y + 49}, 0, 4);
        }
    }
    const std::chrono::duration<double, std::micro> taken = std::chrono::steady_clock::now() - start;
    printf("    %.1f us a frame, %zu calls\n", taken.count() / frames, list.Runs().size());
    CHECK(list.Runs().size() == std::size(shaders));
}

TEST(ui, a_scissor_counts_only_where_it_cuts)
{
    const Irect scissor{{10, 10}, {20, 20}};
    CHECK(UIDrawList::Clip({10, 10, 20, 20}, scissor) == UIDrawList::Cut::Whole);
    CHECK(UIDrawList::Clip({9, 10, 20, 20}, scissor) == UIDrawList::Cut::Part);
    CHECK(UIDrawList::Clip({20, 10, 30, 20}, scissor) == UIDrawList::Cut::Nothing);
}

TEST(ui, a_text_is_read_in_its_encoding)
{
    CHECK((characters("a\xD0\xB1\xE2\x80\xA6", true) == xr_vector<u16>{'a', 0x431, 0x2026}));
    CHECK((characters("a\xD0\xB1", false) == xr_vector<u16>{'a', 0xD0, 0xB1}));
    // One byte of a code page makes all of it a text of bytes.
    CHECK((characters("\xD0\xB1\xE1", true) == xr_vector<u16>{0xD0, 0xB1, 0xE1}));
}

TEST(ui, a_mark_of_a_key_is_one_sign)
{
    for (u32 action : {0u, 1u, 32u, 63u, 64u, 255u, 256u, 4095u})
    {
        const xr_string text = xr_string("<") + ActionMark(action).data() + ">";
        for (bool utf8 : {false, true})
        {
            TextSign sign;
            TextSigns signs({text.data(), text.size()}, utf8);
            CHECK(signs.Next(sign) && sign.code == '<' && !sign.action);
            CHECK(signs.Next(sign) && sign.code == action && sign.action, "%u read as %u", action, sign.code);
            CHECK(signs.Next(sign) && sign.code == '>' && sign.begin == 4);
            CHECK(!signs.Next(sign));
        }
    }
    // The end of the text cut it.
    const xr_string whole = ActionMark(70).data();
    CHECK(characters({whole.data(), 2}, false).size() == 2);
}

TEST(ui, a_string_names_the_keys_of_actions)
{
    const xr_string mark = ActionMark(kJUMP).data();
    CHECK(xr_string(Localization::with_marks("[$$ACTION_jump$$] $$ACTION_jump$$", "test").c_str()) ==
        "[" + mark + "] " + mark);
    CHECK(xr_string(Localization::with_marks("$$ACTION_no_such$$ $$ACTION_jump$$", "test").c_str()) ==
        "$$ACTION_no_such$$ " + mark);
    CHECK(xr_string(Localization::with_marks("$$ACTION_jump", "test").c_str()) == "$$ACTION_jump");
}

TEST(ui, a_text_that_is_no_id_stays_the_text)
{
    xr_string shown = "kept";
    for (const xr_string& text : {xr_string(), xr_string("two words"), xr_string("a\nline"), xr_string(129, 'a'),
             xr_string("st_no_such_string")})
        CHECK(!StringTable().TranslateIfId(text, shown));
    CHECK(shown == "kept");
    CHECK(StringTable().Format("%u of %s", 3u, "five") == "3 of five");
}
