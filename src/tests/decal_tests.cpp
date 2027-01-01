// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Marks on surfaces and bodies (Render/da_decal_marks.h): the box one is thrown through, the pane its picture rests on, the
// bones that carry it, whose place a new one takes and how an old one fades.

#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Core/gvk_types.h"
#include "Layers/Vulkan/Render/da_decal_marks.h"

#include "check.h"

using namespace xray::render;

namespace
{
Fvector random_direction(tests::Random& random)
{
    Fvector v;
    do
        v.set(random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f));
    while (v.square_magnitude() > 1.f || v.square_magnitude() < .01f);
    return v.normalize();
}

// Where a point lies in the picture: -1..1 across it, y up, z into the surface.
Fvector in_box(const DecalBox& box, const Fvector& p)
{
    Fvector d;
    d.sub(p, box.c);
    return Fvector().set(d.dotproduct(box.x) / box.x.square_magnitude(), d.dotproduct(box.y) / box.y.square_magnitude(),
        d.dotproduct(box.z) / box.z.square_magnitude());
}

DecalMark mark_at(const Fvector& point, u16 look = 0, const void* body = nullptr)
{
    DecalMark mark;
    mark.box = decal_box(point, Fvector().set(0.f, 1.f, 0.f), .1f, 0.f);
    mark.life = 1.f;
    mark.look = look;
    mark.body = body;
    return mark;
}
} // namespace

// A camera at the point looking into the surface, the picture on its unit square.
TEST(decal, box_is_a_camera_on_the_surface)
{
    tests::Random random;
    for (u32 i = 0; i < 2000; ++i)
    {
        const Fvector normal = i < 3 ? Fvector().set(i == 0 ? 1.f : 0.f, i == 1 ? 1.f : 0.f, i == 2 ? 1.f : 0.f) : random_direction(random);
        const Fvector point = Fvector().set(random(-50.f, 50.f), random(-50.f, 50.f), random(-50.f, 50.f));
        const float size = random(.03f, 1.5f), angle = random(-.35f, .35f);

        Fvector top{0.f, 1.f, 0.f}, at, right, up;
        if (_abs(normal.y) > .99f)
            top.set(1.f, 0.f, 0.f);
        at.sub(point, normal);
        right.crossproduct(top, normal);
        up.crossproduct(normal, right);
        Fmatrix view, scale, turn;
        view.build_camera(point, at, up);
        scale.scale(1.f / size, 1.f / size, 1.f / size);
        view.mulA_43(scale);
        turn.rotateZ(angle);
        view.mulA_43(turn);

        const DecalBox box = decal_box(point, normal, size, angle);
        for (u32 k = 0; k < 4; ++k)
        {
            Fvector p = random_direction(random), camera;
            p.mul(size).add(point);
            view.transform_tiny(camera, p);
            const Fvector own = in_box(box, p);
            CHECK_NEAR(own.x, camera.x, 2e-3f, "normal %.2f %.2f %.2f", normal.x, normal.y, normal.z);
            CHECK_NEAR(own.y, camera.y, 2e-3f, "normal %.2f %.2f %.2f", normal.x, normal.y, normal.z);
        }
        Fvector inward;
        inward.normalize(box.z);
        CHECK_NEAR(inward.dotproduct(normal), -1.f, 1e-4f, "the box looks into the surface");
        CHECK(box.z.magnitude() >= .05f - EPS && box.z.magnitude() <= _max(size, .05f) + EPS, "a box of %.3f is %.3f deep", size, box.z.magnitude());
    }
}

// A pane in the plane z = 0 that ends at x = 0, seen from the side of -z; there it is open, or a frame stands before it.
TEST(decal, a_picture_rests_where_no_corner_hangs_over_an_edge)
{
    const auto rests = [](float x, bool frame) {
        const DecalBox box = decal_box(Fvector().set(x, 1.f, 0.f), Fvector().set(0.f, 0.f, -1.f), .1f, .2f);
        return decal_rests(box, [&](const Fvector& from, const Fvector& direction, float range) {
            if (direction.z > .5f)
            {
                const float t = -from.z / direction.z;
                return t >= 0.f && t <= range && from.x + direction.x * t < 0.f;
            }
            if (!frame || direction.x < EPS)
                return false;
            const float t = -from.x / direction.x, z = from.z + direction.z * t;
            return t >= 0.f && t <= range && z > -.2f && z < 0.f;
        });
    };
    CHECK(rests(-1.f, false), "in the middle of the pane");
    CHECK(!rests(-.02f, false), "over the open edge");
    CHECK(rests(-.02f, true), "beside the frame");
    CHECK(!rests(1.f, false), "off the pane");
}

TEST(decal, a_box_goes_where_its_body_goes)
{
    tests::Random random;
    for (u32 i = 0; i < 200; ++i)
    {
        Fmatrix body;
        body.setHPB(random(-3.f, 3.f), random(-1.5f, 1.5f), random(-3.f, 3.f));
        body.c.set(random(-50.f, 50.f), random(-50.f, 50.f), random(-50.f, 50.f));
        const DecalBox box = decal_box(random_direction(random), random_direction(random), .2f, random(-.35f, .35f));
        const DecalBox carried = decal_carry(body, box);
        for (const auto part : {&DecalBox::x, &DecalBox::y, &DecalBox::z})
        {
            Fvector axis;
            body.transform_dir(axis, box.*part);
            CHECK(axis.similar(carried.*part, 1e-3f), "an axis of box %u", i);
        }
        Fvector centre;
        body.transform_tiny(centre, box.c);
        CHECK(centre.similar(carried.c, 1e-3f), "the centre of box %u", i);
    }
    // Under a transform that shears, it is a box still.
    Fmatrix shear;
    shear.identity();
    shear.j.set(.4f, 1.f, 0.f);
    const DecalBox box = decal_carry(shear, decal_box({}, random_direction(random), .2f, .1f));
    CHECK_NEAR(box.x.dotproduct(box.y), 0.f, 1e-5f, "x and y");
    CHECK_NEAR(box.x.dotproduct(box.z), 0.f, 1e-5f, "x and z");
    CHECK_NEAR(box.y.dotproduct(box.z), 0.f, 1e-5f, "y and z");
}

TEST(decal, a_hold_is_the_strongest_bones_of_the_face)
{
    SkinVertex face[3]{};
    const u16 bones[3][4]{{1, 2, 3, 4}, {1, 5, 6, 7}, {1, 8, 9, 10}};
    const float weights[3]{.7f, .2f, .06f};
    for (u32 v = 0; v < 3; ++v)
        skin_set_links(face[v], bones[v], weights, 4);
    const DecalHold hold = DecalHold::of(face, {.5f, .3f, .2f});
    CHECK(hold.bone[0] == 1 && hold.bone[1] == 2 && hold.bone[2] == 5, "%u %u %u", hold.bone[0], hold.bone[1], hold.bone[2]);
    CHECK_NEAR(hold.share[0] + hold.share[1] + hold.share[2] + hold.share[3], 1.f, 1e-5f, "the shares are one in sum");

    skin_set_links(face[0], bones[0], weights, 1);
    face[1] = face[2] = face[0];
    const DecalHold rigid = DecalHold::of(face, {1.f, 0.f, 0.f});
    CHECK(rigid.bone[0] == 1 && rigid.share[0] == 1.f && rigid.share[1] == 0.f, "a rigid part holds by one bone");

    Fmatrix pose[2];
    pose[0].translate(2.f, 0.f, 0.f);
    pose[1].translate(0.f, 4.f, 0.f);
    DecalHold two;
    two.bone[1] = 1;
    two.share[0] = .25f;
    two.share[1] = .75f;
    const Fmatrix blend = two.pose([&](u16 bone) -> const Fmatrix& { return pose[bone]; });
    CHECK(blend.c.similar(Fvector().set(.5f, 3.f, 0.f), 1e-5f), "%.2f %.2f %.2f", blend.c.x, blend.c.y, blend.c.z);
}

TEST(decal, a_mark_takes_the_place_of_its_double)
{
    DecalMarks marks;
    int door = 0;
    marks.add(mark_at({1.f, 0.f, 0.f}), {1.f, 0.f, 0.f});
    marks.add(mark_at({1.01f, 0.f, 0.f}), {1.01f, 0.f, 0.f});
    CHECK(marks.size() == 1, "%u after a double", marks.size());
    marks.add(mark_at({1.f, 0.f, 0.f}, 1), {1.f, 0.f, 0.f});
    marks.add(mark_at({1.f, 0.f, 0.f}, 0, &door), {1.f, 0.f, 0.f});
    marks.add(mark_at({1.05f, 0.f, 0.f}), {1.05f, 0.f, 0.f});
    CHECK(marks.size() == 4, "%u of other looks, bodies and places", marks.size());
    marks.remove(&door);
    CHECK(marks.size() == 3, "%u after the door went", marks.size());
    marks.clear();
    CHECK(!marks.size(), "none after a clear");
}

TEST(decal, past_the_budget_the_oldest_goes)
{
    DecalMarks marks;
    const auto place = [](u32 i) { return Fvector().set(float(i), 0.f, 0.f); };
    for (u32 i = 0; i < g_mark_rules->budget; ++i)
        marks.add(mark_at(place(i)), place(i));
    // The first is made again and is young.
    marks.add(mark_at(place(0)), place(0));
    for (u32 i = 0; i < 100; ++i)
        marks.add(mark_at(place(g_mark_rules->budget + i)), place(g_mark_rules->budget + i));
    CHECK(marks.size() == g_mark_rules->budget, "%u", marks.size());
    u32 old = 0, first = 0;
    for (u32 i = 0; i < marks.size(); ++i)
    {
        const float x = marks[i].box.c.x;
        first += x == 0.f;
        old += x > 0.f && x < 100.5f;
    }
    CHECK(first == 1 && old == 0, "the first is there %u times, of the hundred after it %u are left", first, old);
}

TEST(decal, a_mark_fades_to_what_its_blend_leaves_alone)
{
    using namespace gvk;
    const DecalBlend twice = decal_blend(LEGACY_BLEND_DESTCOLOR, LEGACY_BLEND_SRCCOLOR);
    CHECK(twice.neutral == .5f && twice.colour == 1.f && twice.alpha == 0.f, "multiplied twice over");
    const DecalBlend once = decal_blend(LEGACY_BLEND_DESTCOLOR, LEGACY_BLEND_ZERO);
    CHECK(once.neutral == 1.f && once.colour == 1.f, "multiplied");
    const DecalBlend over = decal_blend(LEGACY_BLEND_SRCALPHA, LEGACY_BLEND_INVSRCALPHA);
    CHECK(over.colour == 0.f && over.alpha == 1.f, "laid over");
    const DecalBlend added = decal_blend(LEGACY_BLEND_ONE, LEGACY_BLEND_ONE);
    CHECK(added.neutral == 0.f && added.colour == 1.f, "added");
}
