// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"

#include "Common/math/Damp.h"
#include "xrEngine/Effector.h"
#include "xrEngine/EffectorPP.h"
#include "xrEngine/camera/CameraPose.h"
#include "xrEngine/camera/CameraRig.h"
#include "xrEngine/device.h"

#include "check.h"

namespace
{
void check_same(const Fmatrix& a, const Fmatrix& b, float tolerance, const char* what)
{
    CHECK(a.i.similar(b.i, tolerance) && a.j.similar(b.j, tolerance) && a.k.similar(b.k, tolerance) &&
            a.c.similar(b.c, tolerance * 10.f),
        "%s: k %f %f %f / %f %f %f, c %f %f %f / %f %f %f", what, VPUSH(a.k), VPUSH(b.k), VPUSH(a.c), VPUSH(b.c));
}

Fmatrix random_frame(tests::Random& random, float reach)
{
    Fmatrix frame;
    frame.setHPB(random(-PI, PI), random(-1.5f, 1.5f), random(-PI, PI));
    frame.c = { random(-reach, reach), random(-reach, reach), random(-reach, reach) };
    return frame;
}
} // namespace

// ---- values that go after a target

TEST(camera, dampers_do_not_depend_on_the_frame_rate)
{
    float followed[3], shared[3], offset[3], speed[3];
    const int rates[] = { 30, 60, 240 };
    for (int i = 0; i < 3; ++i)
    {
        const float step = 1.f / float(rates[i]);
        followed[i] = shared[i] = 0.f;
        offset[i] = 0.7f;
        speed[i] = -1.5f;
        for (int frame = 0; frame < rates[i] / 2; ++frame)
        {
            followed[i] = Damp::follow(followed[i], 1.f, Damp::left(0.2f, step));
            shared[i] = Damp::follow(shared[i], 1.f, Damp::left_of_share(0.9f, step));
            Damp::settle(offset[i], speed[i], 0.15f, step);
        }
    }
    CHECK_NEAR(followed[0], 1.f - std::exp2(-2.5f), 1e-4f);
    CHECK_NEAR(shared[1], 1.f - std::pow(0.9f, 30.f), 1e-4f);
    for (int i = 1; i < 3; ++i)
    {
        CHECK_NEAR(followed[i], followed[0], 1e-3f);
        CHECK_NEAR(shared[i], shared[0], 1e-3f);
        CHECK_NEAR(offset[i], offset[0], 1e-3f);
        CHECK_NEAR(speed[i], speed[0], 1e-3f);
    }
}

TEST(camera, a_settling_offset_does_not_pass_zero)
{
    float offset = 1.f, speed = 0.f, before = 1.f;
    for (int frame = 0; frame < 120; ++frame)
    {
        Damp::settle(offset, speed, 0.1f, 1.f / 60.f);
        CHECK(offset >= 0.f && offset <= before, "frame %d: %f after %f", frame, offset, before);
        before = offset;
    }
    CHECK_NEAR(offset, 0.f, 1e-4f);

    // A frame without time changes nothing.
    offset = 0.5f;
    speed = 0.25f;
    Damp::settle(offset, speed, 0.1f, 0.f);
    CHECK_NEAR(offset, 0.5f, 1e-6f);
    CHECK_NEAR(speed, 0.25f, 1e-6f);
    CHECK_NEAR(Damp::left_of_share(0.5f, 0.f), 1.f, 0.f);
}

// ---- the pose

TEST(camera, a_pose_is_its_matrix)
{
    tests::Random random;
    for (int i = 0; i < 2000; ++i)
    {
        const Fmatrix frame = random_frame(random, 50.f), local = random_frame(random, 1.f);
        CameraPose pose;
        pose.place(frame);
        check_same(pose.matrix(), frame, 1e-4f, "place");

        CameraPose looked;
        looked.position = frame.c;
        looked.look(frame.k, frame.j);
        check_same(looked.matrix(), frame, 2e-3f, "look");

        Fmatrix both;
        both.mul(frame, local);
        CameraPose moved = pose;
        moved.step(local);
        check_same(moved.matrix(), both, 1e-3f, "step");

        const float h = random(-PI, PI), p = random(-1.f, 1.f), b = random(-1.f, 1.f);
        Fmatrix angles;
        angles.setHPB(h, p, b);
        both.mul(frame, angles);
        both.c = frame.c;
        CameraPose turned = pose;
        turned.turn(h, p, b);
        check_same(turned.matrix(), both, 1e-3f, "turn");

        // The way from a pose to another leads there.
        CameraPose there = pose;
        there.step(offset_between(pose, moved));
        check_same(there.matrix(), moved.matrix(), 2e-3f, "offset_between");
        there = pose;
        there.approach(moved, 1.f);
        check_same(there.matrix(), moved.matrix(), 2e-3f, "approach");
    }
}

TEST(camera, half_a_step_twice_is_the_whole_step)
{
    tests::Random random;
    for (int i = 0; i < 500; ++i)
    {
        Fmatrix local;
        local.setHPB(random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f));
        local.c.set(0.f, 0.f, 0.f);
        CameraPose whole, halves;
        whole.step(local);
        halves.step(local, 0.5f);
        halves.step(local, 0.5f);
        check_same(halves.matrix(), whole.matrix(), 1e-3f, "two halves");
    }
}

TEST(camera, what_is_carried_stays_where_it_was_on_the_carrier)
{
    tests::Random random;
    for (int i = 0; i < 500; ++i)
    {
        CameraPose from, to, thing;
        from.place(random_frame(random, 5.f));
        to.place(random_frame(random, 5.f));
        thing.place(random_frame(random, 5.f));

        Fmatrix back, held, expected;
        back.invert(from.matrix());
        held.mul(back, thing.matrix());
        expected.mul(to.matrix(), held);
        thing.carry(from, to);
        check_same(thing.matrix(), expected, 2e-3f, "carry");
    }
}

TEST(camera, a_view_straight_up_has_a_turn)
{
    CameraPose pose;
    pose.look({ 0.f, 1.f, 0.f }, { 0.f, 1.f, 0.f });
    const Fmatrix frame = pose.matrix();
    CHECK(_valid(frame));
    CHECK_NEAR(frame.k.y, 1.f, 1e-3f);
    CHECK_NEAR(frame.i.dotproduct(frame.j), 0.f, 1e-3f);
}

// ---- the rig

namespace
{
constexpr auto shake_type = ECamEffectorType(cefNext + 100);
constexpr auto other_type = ECamEffectorType(cefNext + 101);

// Keeps the picture from being shown: there is no renderer here. The rest of the rig does not see it.
struct Blind final : CEffectorCam
{
    Blind() : CEffectorCam(cefDemo, 1000.f) {}
    bool AbsolutePositioning() override { return true; }
    bool SetsDevice() const override { return true; }
};

struct Shake final : CEffectorCam
{
    Fvector move{ 0.f, 0.f, 0.f };
    float turn{};
    bool absolute{}, ends{};
    Delegate<void()> on_process;
    static inline int alive = 0;
    static inline xr_vector<int> order;
    int number{};

    Shake(ECamEffectorType type, bool hands) : CEffectorCam(type, 1000.f)
    {
        ++alive;
        SetHudAffect(hands);
    }
    ~Shake() override { --alive; }
    bool AbsolutePositioning() override { return absolute; }
    bool ProcessCam(CameraPose& view) override
    {
        order.push_back(number);
        if (!on_process.empty())
            on_process();
        if (absolute)
            view.position = move;
        else
        {
            Fmatrix local;
            local.setHPB(turn, 0.f, 0.f);
            local.c = move;
            view.step(local);
        }
        return !ends;
    }
};

struct Bench
{
    CameraRig rig;
    CameraPose camera;

    explicit Bench(float seconds = 1.f / 60.f)
    {
        Device.fWidth_2 = Device.fHeight_2 = 100.f;
        Device.fTimeDelta = seconds;
        rig.AddCamEffector(xr_new<Blind>());
        Shake::order.clear();
    }
    void frame(ViewOf whose = ViewOf::PlayersEyes) { rig.update(camera, this, whose); }
    Shake* add(ECamEffectorType type, const Fvector& move, bool hands = true)
    {
        auto* shake = xr_new<Shake>(type, hands);
        shake->move = move;
        rig.AddCamEffector(shake);
        return shake;
    }
};

struct Remover
{
    CameraRig* rig{};
    int called{};
    void remove_both()
    {
        ++called;
        rig->RemoveCamEffector(shake_type);
        rig->RemoveCamEffector(other_type);
    }
    void add_another()
    {
        ++called;
        rig->AddCamEffector(xr_new<Shake>(shake_type, true));
    }
};
} // namespace

TEST(camera, an_effect_is_there_as_soon_as_it_is_added)
{
    Bench bench;
    Shake* first = bench.add(shake_type, { 0.1f, 0.f, 0.f });
    CHECK(bench.rig.GetCamEffector(shake_type) == first);
    CHECK(bench.rig.RequestCamEffectorId() == effCustomEffectorStartID);
    bench.frame();
    CHECK_NEAR(bench.rig.Position().x, 0.1f, 1e-4f);

    // Another of the type takes its place.
    Shake* second = bench.add(shake_type, { 0.f, 0.2f, 0.f });
    CHECK(bench.rig.GetCamEffector(shake_type) == second);
    CHECK(Shake::alive == 1, "%d effects are alive", Shake::alive);
    bench.rig.RemoveCamEffector(shake_type);
    CHECK(!bench.rig.GetCamEffector(shake_type));
    CHECK(Shake::alive == 0);
}

TEST(camera, the_latest_effect_comes_first_and_the_scene_last)
{
    Bench bench;
    bench.add(shake_type, {})->number = 1;
    Shake* scene = bench.add(ECamEffectorType(cefNext + 102), { 5.f, 6.f, 7.f });
    scene->number = 2;
    scene->absolute = true;
    bench.add(other_type, {})->number = 3;
    bench.frame();
    CHECK(Shake::order == (xr_vector<int>{ 3, 1, 2 }));
    CHECK(bench.rig.Position().similar({ 5.f, 6.f, 7.f }, 1e-4f));
    bench.rig.RemoveCamEffector(scene->GetType());
    bench.frame();
    CHECK(bench.rig.Position().magnitude() < 1e-3f, "a scene ends with a cut");
}

TEST(camera, effects_may_go_while_the_view_is_made)
{
    Bench bench;
    Remover remover{ &bench.rig };
    bench.add(shake_type, { 0.1f, 0.f, 0.f })->number = 1;
    Shake* latest = bench.add(other_type, {});
    latest->number = 2;
    latest->on_process = MakeDelegate<&Remover::remove_both>(&remover);
    bench.frame();
    // It has removed itself and the one after it, which was not run any more.
    CHECK(Shake::order == (xr_vector<int>{ 2 }));
    CHECK(Shake::alive == 0);
    CHECK(remover.called == 1);

    // One that ends by itself says so once, and what is added for it is there in the next frame.
    remover.called = 0;
    Shake* ending = bench.add(shake_type, {});
    ending->ends = true;
    ending->m_on_b_remove_callback = MakeDelegate<&Remover::add_another>(&remover);
    bench.frame();
    CHECK(remover.called == 1);
    CHECK(Shake::alive == 1);
    CHECK(bench.rig.GetCamEffector(shake_type) != nullptr);
    bench.rig.drop_effects();
    CHECK(Shake::alive == 0);
    CHECK(bench.rig.GetCamEffector(cefDemo) != nullptr, "a demo outlives the player");
}

TEST(camera, a_lost_step_dies_out_and_a_chain_has_no_seam)
{
    Bench bench;
    bench.add(shake_type, { 0.1f, 0.f, 0.f });
    bench.frame();
    bench.rig.RemoveCamEffector(shake_type);
    float before = 0.1f;
    for (int i = 0; i < 60; ++i)
    {
        bench.frame();
        const float now = bench.rig.Position().x;
        CHECK(now <= before + 1e-5f && now >= -1e-5f && before - now < 0.05f, "frame %d: %f after %f", i, now, before);
        before = now;
    }
    CHECK_NEAR(before, 0.f, 1e-4f);

    // One goes on from where another has ended.
    bench.add(shake_type, { 0.1f, 0.f, 0.f });
    bench.frame();
    for (int i = 0; i < 10; ++i)
    {
        bench.add(shake_type, { 0.1f, 0.f, 0.f });
        bench.frame();
        CHECK_NEAR(bench.rig.Position().x, 0.1f, 1e-4f);
    }
}

TEST(camera, the_hands_go_with_the_effects_that_take_them)
{
    Bench bench;
    bench.add(shake_type, { 0.f, 0.1f, 0.f }, false);
    bench.frame();
    CHECK_NEAR(bench.rig.Position().y, 0.1f, 1e-4f);
    CHECK_NEAR(bench.rig.hands().position.y, 0.f, 1e-4f);
    bench.add(other_type, { 0.05f, 0.f, 0.f }, true);
    bench.frame();
    CHECK_NEAR(bench.rig.Position().x, 0.05f, 1e-4f);
    CHECK_NEAR(bench.rig.hands().position.x, 0.05f, 1e-4f);
    CHECK_NEAR(bench.rig.hands().position.y, 0.f, 1e-4f);

    // From outside neither shows; in another's eyes a scene does not either.
    bench.add(ECamEffectorType(cefNext + 102), { 3.f, 0.f, 0.f })->absolute = true;
    bench.frame(ViewOf::PlayerFromOutside);
    CHECK_NEAR(bench.rig.Position().x, 3.f, 1e-4f);
    bench.frame(ViewOf::Another);
    CHECK_NEAR(bench.rig.Position().magnitude(), 0.f, 1e-4f);
}

TEST(camera, another_camera_is_come_to_without_a_jump)
{
    float seen[2][2];
    const int rates[] = { 30, 240 };
    for (int i = 0; i < 2; ++i)
    {
        Bench bench(1.f / float(rates[i]));
        bench.frame();
        CameraPose near_by;
        near_by.position.set(2.f, 0.f, 0.f);
        int other = 0;
        float before = 0.f;
        for (int frame = 1; frame <= rates[i]; ++frame)
        {
            bench.rig.update(near_by, &other, ViewOf::PlayersEyes);
            const float now = bench.rig.Position().x;
            CHECK(now >= before - 1e-4f && now <= 2.f + 1e-4f);
            before = now;
            if (frame == rates[i] / 10)
                seen[i][0] = now;
        }
        CHECK_NEAR(before, 2.f, 1e-2f);

        CameraPose far_away;
        far_away.position.set(200.f, 0.f, 0.f);
        bench.rig.update(far_away, &far_away, ViewOf::PlayersEyes);
        CHECK_NEAR(bench.rig.Position().x, 200.f, 1e-3f);
    }
    CHECK_NEAR(seen[0][0], seen[1][0], 2e-3f);
}
