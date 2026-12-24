// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What stands over the motions of a skeleton, without a skeleton: the order of the layers, their weights, their end.
#include "xrCore/xrCore.h"

#include "xrCore/Animation/PoseLayers.h"
#include "Include/xrRender/animation_blend.h"

#include "check.h"

#include <algorithm>
#include <initializer_list>
#include <vector>

namespace
{
constexpr u16 bones = 8;

Fmatrix place_of(const poses::LayerStack& stack, u16 bone, Fmatrix place = Fidentity, const Fmatrix& parent = Fidentity)
{
    poses::apply(stack.of(bone), bone, parent, place);
    return place;
}

Fmatrix at_x(float x) { return Fmatrix().translate(x, 0.f, 0.f); }

BlendRef motion(float now, float length)
{
    const BlendRef plays = BlendRef::take();
    plays->timeCurrent = now;
    plays->timeTotal = length;
    return plays;
}
} // namespace

TEST(layers, what_comes_first_on_a_bone)
{
    poses::LayerStack stack;
    CHECK(stack.of(3).empty());
    // Declared backwards: the place is still first, then the turn of the model's axes, then the bone's own.
    const Fmatrix own = Fmatrix().rotateX(0.7f), model = Fmatrix().rotateY(0.4f);
    CHECK(stack.add({.bone = 3, .kind = poses::LayerKind::BoneTurn, .value = own}, bones));
    CHECK(stack.add({.bone = 3, .kind = poses::LayerKind::ModelTurn, .value = model}, bones));
    CHECK(stack.add({.bone = 3, .kind = poses::LayerKind::ModelPlace, .value = at_x(2.f)}, bones));
    CHECK(stack.add({.bone = 7, .kind = poses::LayerKind::ModelPlace, .value = at_x(7.f)}, bones));
    CHECK(stack.add({.bone = 0, .kind = poses::LayerKind::ModelPlace, .value = at_x(9.f)}, bones));
    CHECK(stack.of(3).size() == 3 && stack.of(7).size() == 1 && stack.of(0).size() == 1 && stack.of(5).empty());

    const Fmatrix is = place_of(stack, 3);
    const Fmatrix must = Fmatrix().mul_43(model, own);
    CHECK_NEAR(is.c.x, 2.f, 1e-6f);
    CHECK(is.i.distance_to(must.i) < 1e-5f && is.k.distance_to(must.k) < 1e-5f);
    CHECK_NEAR(place_of(stack, 7).c.x, 7.f, 0.f);

    // Among equals the lesser order, then the one declared earlier: the last place wins.
    CHECK(stack.add({.bone = 5, .kind = poses::LayerKind::ModelPlace, .order = 1, .value = at_x(1.f)}, bones));
    CHECK(stack.add({.bone = 5, .kind = poses::LayerKind::ModelPlace, .value = at_x(2.f)}, bones));
    CHECK_NEAR(place_of(stack, 5).c.x, 1.f, 0.f);
    CHECK(stack.add({.bone = 5, .kind = poses::LayerKind::ModelPlace, .order = 1, .value = at_x(3.f)}, bones));
    CHECK_NEAR(place_of(stack, 5).c.x, 3.f, 0.f);

    // The one after all others hangs on the parent.
    CHECK(stack.add({.bone = 5, .kind = poses::LayerKind::ParentPlace, .value = at_x(1.f)}, bones));
    CHECK_NEAR(place_of(stack, 5, Fidentity, at_x(10.f)).c.x, 11.f, 1e-6f);
}

TEST(layers, a_number_outlives_its_layer_harmlessly)
{
    poses::LayerStack one, other;
    poses::LayerId first = one.add({.bone = 2, .kind = poses::LayerKind::ModelPlace, .value = at_x(1.f)}, bones);
    const poses::LayerId kept = first;
    const poses::LayerId second = other.add({.bone = 2, .kind = poses::LayerKind::ModelPlace, .value = at_x(2.f)}, bones);
    CHECK(first && second && first != second);
    other.set(kept, at_x(5.f));
    CHECK_NEAR(place_of(other, 2).c.x, 2.f, 0.f);
    one.remove(first);
    CHECK(!first && one.of(2).empty());
    one.set(kept, at_x(5.f));
    poses::LayerId again = kept;
    one.remove(again);
    CHECK(!again && one.of(2).empty());
    CHECK(!one.add({.bone = bones}, bones) && !one.add({}, bones));
    other.clear();
    CHECK(other.of(2).empty());
    other.set(second, at_x(5.f));
    CHECK(other.of(2).empty());
}

// Whoever holds a motion sees that it is over, whatever takes its place in the memory.
TEST(layers, a_motion_that_is_over_stays_over)
{
    CHECK(!BlendRef{} && !BlendRef{}.get() && BlendRef{} == BlendRef{});
    const BlendRef first = motion(5.f, 9.f), same = first;
    CHECK(first && same == first && same.get() == first.get());
    first.give_back();
    CHECK(!first && !same && same == first);
    first.give_back();

    std::vector<BlendRef> many;
    for (int i = 0; i < 1000; ++i)
        many.push_back(BlendRef::take());
    CHECK(std::ranges::all_of(many, [&](const BlendRef& played) { return played && played->timeCurrent == 0.f && played != first; }));
    CHECK(!first && !same);
    std::vector<const CBlend*> places;
    for (const BlendRef& played : many)
        places.push_back(played.get());
    std::ranges::sort(places);
    CHECK(std::ranges::adjacent_find(places) == places.end(), "each has a place of its own");

    // What one plays goes over to another, and each still ends by itself.
    many[0]->timeCurrent = 3.f;
    *many[1] = *many[0];
    many[0].give_back();
    CHECK(!many[0] && many[1] && many[1]->timeCurrent == 3.f);
    for (const BlendRef& played : many)
        played.give_back();
    CHECK(std::ranges::none_of(many, [](const BlendRef& played) { return bool(played); }));
}

TEST(layers, a_motion_weighs_a_layer)
{
    poses::LayerStack stack;
    const BlendRef rising = motion(0.5f, 2.f), falling = motion(0.5f, 2.f);
    const poses::LayerId id = stack.add({.bone = 1, .kind = poses::LayerKind::ModelPlace,
        .weight_by = poses::LayerWeight::RisesWithMotion, .motion = rising, .value = at_x(4.f)}, bones);
    CHECK_NEAR(place_of(stack, 1).c.x, 1.f, 1e-5f);
    CHECK(!poses::cover(stack.of(1), 1));
    rising->timeCurrent = 2.f;
    CHECK_NEAR(place_of(stack, 1).c.x, 4.f, 1e-5f);
    CHECK(poses::cover(stack.of(1), 1));

    stack.weigh(id, poses::LayerWeight::FallsWithMotion, falling);
    CHECK_NEAR(place_of(stack, 1).c.x, 3.f, 1e-5f);
    // The end of the motion leaves the layer where the motion took it.
    rising.give_back();
    CHECK_NEAR(place_of(stack, 1).c.x, 3.f, 1e-5f);
    falling.give_back();
    CHECK_NEAR(place_of(stack, 1).c.x, 0.f, 0.f);
    // Weighed anew, it is as whole as it was declared.
    stack.weigh(id, poses::LayerWeight::Constant, {});
    CHECK_NEAR(place_of(stack, 1).c.x, 4.f, 0.f);

    // A turn is weighed along its shortest way, as exactly as the engine's quaternions measure an angle.
    const poses::LayerId turn = stack.add({.bone = 6, .kind = poses::LayerKind::BoneTurn, .weight = 0.5f,
        .value = Fmatrix().rotateY(1.f)}, bones);
    CHECK(turn);
    const Fmatrix half = Fmatrix().rotateY(0.5f), is = place_of(stack, 6);
    CHECK(is.i.distance_to(half.i) < 3e-3f && is.k.distance_to(half.k) < 3e-3f);
}

// The number a pose is known by changes with everything the layers do to it, and with nothing else.
TEST(layers, tell_what_they_do_to_a_pose)
{
    poses::LayerStack stack;
    const auto told = [&stack] {
        poses::PoseStamp stamp;
        stack.tell(stamp);
        return stamp.value();
    };
    const u64 none = told();
    CHECK(none && none == told());
    const BlendRef turned = motion(0.f, 1.f), another = motion(0.f, 1.f);
    poses::LayerId id = stack.add({.bone = 2, .kind = poses::LayerKind::MotionTurn, .motion = turned, .value = at_x(1.f)}, bones);
    const u64 one = told();
    CHECK(one != none && one == told());

    stack.set(id, at_x(1.f));
    CHECK(told() == one);
    stack.set(id, at_x(1.0001f));
    CHECK(told() != one);
    stack.set(id, at_x(1.f));
    stack.weigh(id, poses::LayerWeight::Constant, another);
    CHECK(told() != one, "the layer turns another motion");
    stack.weigh(id, poses::LayerWeight::RisesWithMotion, turned);
    const u64 begun = told();
    turned->timeCurrent = 0.5f;
    CHECK(told() != begun, "the layer weighs more");
    stack.remove(id);
    CHECK(told() == none);

    // A motion that takes the place of an ended one is another one.
    poses::PoseStamp before, after;
    before.add(another);
    another.give_back();
    const BlendRef next = motion(0.f, 1.f);
    after.add(next);
    CHECK(before.value() != after.value());
    next.give_back();
    turned.give_back();
}
