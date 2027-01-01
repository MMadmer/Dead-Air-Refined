// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Who holds the clock and the sounds of the game (pauseMngr, xrCore/FTimer.h): each lets go of his own hold alone, and the
// sounds stand and go on by the same list as the clock.

#include "xrCore/xrCore.h"

#include "check.h"

using Word = pauseMngr::Word;

TEST(pause, everybody_lets_go_of_his_own)
{
    pauseMngr world;
    const u32 song = world.SoundBegins();
    CHECK(!world.Paused() && !world.Holds(song));

    world.Say(Word::Stop, true, true, "key");
    CHECK(world.Paused() && world.Holds(song) && world.HoldsWorld());
    const u32 click = world.SoundBegins();
    CHECK(!world.Holds(click), "what begins in a pause is heard");

    world.Say(Word::Stop, true, true, "menu");
    CHECK(world.Holds(click));
    world.Say(Word::None, true, true, "menu");
    CHECK(world.Paused() && world.Holds(song) && !world.Holds(click));
    world.Say(Word::None, true, true, "key");
    CHECK(!world.Paused() && !world.Holds(song) && !world.HoldsSounds() && !world.HoldsWorld());
    world.Say(Word::None, true, true, "key");
    CHECK(!world.Paused() && !world.HoldsSounds(), "nobody lets go twice");
}

TEST(pause, somebody_lets_the_world_run_over_it)
{
    pauseMngr world;
    world.Say(Word::Stop, true, true, "key");
    world.Say(Word::Run, true, true, "photo");
    world.Say(Word::Run, true, true, "photo");
    CHECK(!world.Paused() && !world.HoldsSounds() && !world.HoldsWorld());
    const u32 step = world.SoundBegins();
    world.Say(Word::None, true, true, "photo");
    CHECK(world.Paused() && world.Holds(step), "the pause beneath takes what has begun meanwhile");
}

TEST(pause, world_goes_on_whoever_held_it)
{
    pauseMngr world;
    const int first{}, second{};
    const u32 song = world.SoundBegins();
    world.Say(Word::Stop, false, true, "film", &first);
    CHECK(!world.Paused() && world.HoldsWorld());
    world.Say(Word::Stop, true, true, "film", &second);
    world.Say(Word::Stop, true, false, "script");
    world.Resume();
    CHECK(!world.Paused());
    CHECK(world.Holds(song), "who held the sounds alone has them still");
    world.Say(Word::None, true, true, "film", &first);
    CHECK(!world.HoldsSounds());
}
