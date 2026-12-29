// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What windows know of the game: a view is told of a change once and of nothing else, a hidden one of all that changed
// meanwhile, and the game's side is asked once a frame at the most.
#include "ui_paper.h"

#include "xrInterface/Model/Hud.h"
#include "xrInterface/Model/ViewModel.h"

namespace
{
struct SThing
{
    u16 id;
    int worn;
    [[nodiscard]] u16 key() const { return id; }
    bool operator==(const SThing&) const = default;
};

struct Shelf final : ui::Model
{
    ui::Field<int> money{*this};
    ui::Field<bool> open{*this, true};
    ui::List<SThing> things{*this};
    ui::Command<u16> take;
    ui::Query<bool, u16> may;
};
} // namespace

TEST(interface_model, a_view_is_told_of_what_changed_and_of_it_alone)
{
    Shelf shelf;
    ui::Binder binder;
    int money = -1, moneys = 0, opens = 0, lists = 0;
    binder.Bind(shelf.money, [&](int now) { money = now; ++moneys; });
    binder.Bind(shelf.open, [&](bool) { ++opens; });
    binder.Watch(shelf.things, [&] { ++lists; });

    CHECK(binder.Show(shelf) && moneys == 1 && opens == 1 && lists == 1 && !money);
    CHECK(!binder.Show(shelf));

    shelf.money = 250;
    shelf.money = 250;
    CHECK(binder.Show(shelf) && money == 250 && moneys == 2 && opens == 1 && lists == 1);

    // What was hidden shows the last value, not every one between.
    for (int i = 0; i < 9; ++i)
        shelf.money = i;
    CHECK(binder.Show(shelf) && money == 8 && moneys == 3);

    binder.Forget();
    CHECK(binder.Show(shelf) && moneys == 4 && opens == 2 && lists == 2);
}

TEST(interface_model, a_change_made_while_it_is_shown_is_shown_the_next_time)
{
    Shelf shelf;
    ui::Binder binder;
    int opens = 0;
    binder.Bind(shelf.open, [&](bool) { ++opens; });
    binder.Bind(shelf.money, [&](int now) { shelf.open = now < 100; });
    binder.Show(shelf);
    CHECK(opens == 1);
    shelf.money = 100;
    CHECK(binder.Show(shelf) && opens == 1);
    CHECK(binder.Show(shelf) && opens == 2 && !shelf.open);
}

TEST(interface_model, one_binder_of_two_models_loses_no_change)
{
    Shelf one, other;
    ui::Binder binder;
    int ones = 0, others = 0;
    binder.Bind(one.money, [&](int) { ++ones; });
    binder.Bind(other.money, [&](int) { ++others; });
    const auto show = [&] { binder.Show(one); binder.Show(other); };
    show();
    CHECK(ones == 1 && others == 1);
    other.money = 1;
    show();
    CHECK(ones == 1 && others == 2);
    other.money = 2;
    one.money = 2;
    show();
    CHECK(ones == 2 && others == 3);
}

TEST(interface_model, the_game_is_asked_once_a_frame_and_after_an_act_again)
{
    const u32 frame = Device.dwFrame;
    Shelf shelf;
    int asked = 0;
    shelf.SetSource([&] { shelf.money = ++asked; });
    shelf.Refresh();
    shelf.Refresh();
    CHECK(asked == 1);
    ++Device.dwFrame;
    shelf.Refresh();
    CHECK(asked == 2);
    shelf.take.Set([&](u16 id) -> pcstr
    {
        shelf.Expire();
        return id ? nullptr : "st_no_such_thing";
    });
    CHECK(!shelf.take(4) && !xr_strcmp(shelf.take(0), "st_no_such_thing"));
    shelf.Refresh();
    CHECK(asked == 3);
    Device.dwFrame = frame;
}

TEST(interface_model, rows_that_stayed_keep_their_number)
{
    Shelf shelf;
    shelf.things.Set({{1, 10}, {2, 20}, {3, 30}});
    const u32 first = shelf.things.Changed();
    CHECK(shelf.things.Ordered() == first && shelf.things.Size() == 3);

    shelf.things.Set({{1, 10}, {2, 20}, {3, 30}});
    CHECK(shelf.things.Changed() == first);

    // One wears: only its row is new, and the order is what it was.
    shelf.things.Set({{1, 10}, {2, 19}, {3, 30}});
    CHECK(shelf.things.Changed() > first && shelf.things.Ordered() == first);
    CHECK(shelf.things.Rows()[0].changed == first && shelf.things.Rows()[1].changed == shelf.things.Changed());

    // One is taken from the front: the others moved and are the same.
    const u32 second = shelf.things.Changed();
    shelf.things.Set({{2, 19}, {3, 30}});
    CHECK(shelf.things.Ordered() > second && shelf.things.Rows()[0].changed == second && shelf.things.Rows()[1].changed == first);
    CHECK(shelf.things.Find(u16(3)) && !shelf.things.Find(u16(1)));

    shelf.things.Clear();
    CHECK(shelf.things.Empty());
}

TEST(interface_model, without_a_game_a_question_has_an_empty_answer)
{
    const Shelf shelf;
    CHECK(!shelf.may(7) && !shelf.take(7) && !shelf.take);
}

TEST(interface_model, a_round_sign_of_a_script_is_known_by_the_name_of_its_picture)
{
    const auto worst = ui::script_sign("ui_inGame2_circle_Hunger_red");
    CHECK(worst && worst->name == shared_str("hunger") && worst->degree == ui::HudScriptSign::Worst);
    const auto nothing = ui::script_sign("ui_ingame2_circle_two_words_empty");
    CHECK(nothing && nothing->name == shared_str("two_words") && nothing->degree == 0);

    for (const pcstr other : {static_cast<pcstr>(nullptr), "", "ui_inGame2_circle_", "ui_inGame2_circle__red", "ui_inGame2_circle_hunger",
             "ui_inGame2_PDA_icon_secret"})
        CHECK(!ui::script_sign(other));
}
