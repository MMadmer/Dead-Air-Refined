// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How near the camera comes while something loads: the pieces of a level (docs/dead-air/XMS_ARCHITECTURE.md 8.3,
// "Streaming") and the levels of the textures (docs/dead-air/VULKAN_RENDERER.md, "Texture streaming"). What a visual of a
// piece, or one a module hangs into a level, may name of the tables it is loaded against, and what the grass of a level
// (level.details) has to have.
#include "xrCore/xrCore.h"

#include "Layers/Vulkan/Render/CameraApproach.h"
#include "Layers/Vulkan/Render/DetailFormat.h"
#include "Layers/Vulkan/Render/VisualCheck.h"

#include "check.h"

#include <array>
#include <string>

using xray::render::CameraApproach;
using xray::render::VisualTables;

namespace
{
CameraApproach of_pieces() { return {0.25f, 5.f, 1.f}; }
CameraApproach of_textures() { return {0.02f, 2.f, 0.1f}; }

// Goes on for some seconds, looked at eight times each.
void go(CameraApproach& approach, Fvector& camera, u32& now, const Fvector& speed, float seconds)
{
    for (float gone = 0.f; gone < seconds; gone += 0.125f)
    {
        now += 125;
        camera.mad(speed, 0.125f);
        approach.look(camera, now);
    }
}

// The buffer, the first vertex and their count, the same of the indices.
using Range = std::array<u32, 6>;
constexpr Range whole{0, 0, 100, 0, 0, 300};

// A visual as a compiler of levels writes it.
struct MadeVisual
{
    std::string file;

    explicit MadeVisual(MT type, u16 shader = 1)
    {
        ogf_header header{};
        header.format_version = xrOGF_FormatVersion;
        header.type = u8(type);
        header.shader_id = shader;
        with(OGF_HEADER, header);
    }

    template <typename Value>
    static std::string_view raw(const Value& value)
    {
        return {reinterpret_cast<const char*>(&value), sizeof(value)};
    }
    static std::string chunk(u32 id, const std::string& body)
    {
        const u32 size = u32(body.size());
        return std::string(raw(id)).append(raw(size)).append(body);
    }

    template <typename... Values>
    MadeVisual& with(u32 id, const Values&... values)
    {
        std::string body;
        (body.append(raw(values)), ...);
        file += chunk(id, body);
        return *this;
    }
    MadeVisual& holds(const MadeVisual& part)
    {
        file += chunk(OGF_CHILDREN, chunk(0, part.file));
        return *this;
    }

    bool sound(const VisualTables& tables, bool alone = false) const
    {
        std::string bytes = file;
        IReader reader(bytes.data(), bytes.size());
        xr_string why;
        const bool good = alone ? sound_visual_file(reader, tables, why) : sound_visual(reader, tables, why);
        CHECK(good == why.empty(), "%s", why.c_str());
        return good;
    }
};

VisualTables small_tables()
{
    return {.shaders = 3, .visuals = 5, .geometry = {.vertices = {100}, .indices = {300}}};
}
} // namespace

TEST(pieces, a_visual_names_only_what_is_there)
{
    const VisualTables tables = small_tables();
    CHECK(MadeVisual(MT_NORMAL).with(OGF_GCONTAINER, whole).sound(tables));
    CHECK(MadeVisual(MT_NORMAL).with(OGF_GCONTAINER, Range{0, 40, 60, 0, 270, 30}).sound(tables));
    CHECK(!MadeVisual(MT_NORMAL, 3).with(OGF_GCONTAINER, whole).sound(tables));
    CHECK(!MadeVisual(MT_NORMAL).sound(tables));
    for (const Range& outside : {Range{1, 0, 100, 0, 0, 300}, Range{0, 0, 100, 1, 0, 300}, Range{0, 1, 100, 0, 0, 300},
             Range{0, 0, 100, 0, 1, 300}, Range{u32(-1), 0, 1, 0, 0, 3}, Range{0, u32(-1), 2, 0, 0, 3},
             Range{0, 0, 1, 0, u32(-1), 2}})
        CHECK(!MadeVisual(MT_NORMAL).with(OGF_GCONTAINER, outside).sound(tables));
    CHECK(!MadeVisual(MT_NORMAL).with(OGF_GCONTAINER, u32(0), u32(0)).sound(tables));

    CHECK(MadeVisual(MT_HIERRARHY, 0).with(OGF_CHILDREN_L, u32(2), u32(0), u32(4)).sound(tables));
    CHECK(!MadeVisual(MT_HIERRARHY, 0).with(OGF_CHILDREN_L, u32(2), u32(0), u32(5)).sound(tables));
    CHECK(!MadeVisual(MT_HIERRARHY, 0).with(OGF_CHILDREN_L, u32(3), u32(0), u32(4)).sound(tables));
    CHECK(!MadeVisual(MT_HIERRARHY, 0).sound(tables));
    CHECK(!MadeVisual(MT_SKELETON_ANIM).with(OGF_GCONTAINER, whole).sound(tables));
}

TEST(pieces, the_windows_of_a_visual_lie_inside_it)
{
    VisualTables tables = small_tables();
    const std::array<u32, 4> reserved{};
    const auto progressive = [&](u32 count, FSlideWindow window) {
        return MadeVisual(MT_PROGRESSIVE).with(OGF_GCONTAINER, whole).with(OGF_SWIDATA, reserved, count, window).sound(tables);
    };
    CHECK(progressive(1, {0, 100, 100}) && progressive(1, {270, 10, 30}));
    CHECK(!progressive(1, {3, 100, 100}) && !progressive(1, {0, 100, 101}));
    CHECK(!progressive(0, {0, 100, 100}) && !progressive(2, {0, 100, 100}));

    FSlideWindow window{0, 100, 100};
    FSlideWindowItem item;
    item.sw = &window;
    item.count = 1;
    tables.windows = {&item, 1};
    const auto tree = [&](u32 id) {
        const std::array<float, 26> definition{};
        return MadeVisual(MT_TREE_PM).with(OGF_GCONTAINER, whole).with(OGF_TREEDEF2, definition).with(OGF_SWICONTAINER, id).sound(tables);
    };
    CHECK(tree(0) && !tree(1) && !tree(u32(-1)));
    window.num_verts = 101;
    CHECK(!tree(0));
}

// A file of its own brings its vertices and its parts, and may still name the level's.
TEST(pieces, a_visual_of_a_module_is_checked_with_its_parts)
{
    const VisualTables tables = small_tables();
    const auto own = [] { return MadeVisual(MT_NORMAL, 0).with(OGF_VERTICES, u32(0), u32(0)).with(OGF_INDICES, u32(0)); };
    CHECK(own().sound(tables, true) && !own().sound(tables));
    CHECK(MadeVisual(MT_NORMAL, 900).with(OGF_TEXTURE, u32(0)).with(OGF_GCONTAINER, whole).sound(tables, true));

    const auto holding = [](const MadeVisual& part) { return MadeVisual(MT_HIERRARHY, 0).holds(part); };
    CHECK(holding(own()).sound(tables, true) && !holding(own()).sound(tables));
    CHECK(!holding(MadeVisual(MT_NORMAL).with(OGF_GCONTAINER, Range{7, 0, 1, 0, 0, 3})).sound(tables, true));
    CHECK(!holding(MadeVisual(MT_SKELETON_GEOMDEF_ST).with(OGF_VERTICES, u32(0)).with(OGF_INDICES, u32(0))).sound(tables, true));

    MadeVisual nested = own();
    for (u32 depth = 0; depth < 3; ++depth)
        nested = holding(nested);
    CHECK(nested.sound(tables, true));
    for (u32 depth = 0; depth < 40; ++depth)
        nested = holding(nested);
    CHECK(!nested.sound(tables, true));
}

TEST(pieces, the_details_of_a_level_are_whole_or_not_there)
{
    struct Made
    {
        std::array<u32, 6> header{DETAIL_VERSION, 2, 0, 0, 4, 3}; // the version, the models, the offsets, the grid
        u32 vertices = 3, indices = 3, slots = 12;
        u32 models = 2;
    };
    const auto sound = [](const Made& made) {
        std::string model{"shader\0texture\0", 15};
        for (const u32 number : {0u, 0u, 0u, made.vertices, made.indices})
            model.append(MadeVisual::raw(number));
        model.append(3 * 20 + 3 * sizeof(u16), '\0');
        std::string models;
        for (u32 id = 0; id < made.models; ++id)
            models += MadeVisual::chunk(id, model);
        std::string bytes = MadeVisual::chunk(0, std::string(MadeVisual::raw(made.header))) + MadeVisual::chunk(1, models) +
            MadeVisual::chunk(2, std::string(made.slots * sizeof(xray::render::DetailSlot), '\0'));
        IReader reader(bytes.data(), bytes.size());
        xr_string why;
        const bool good = xray::render::sound_details(reader, 64, why);
        CHECK(good == why.empty(), "%s", why.c_str());
        return good;
    };
    CHECK(sound({}));
    CHECK(!sound({.header = {DETAIL_VERSION - 1, 2, 0, 0, 4, 3}}));
    CHECK(!sound({.header = {DETAIL_VERSION, 3, 0, 0, 4, 3}}));
    CHECK(!sound({.header = {DETAIL_VERSION, u32(-1), 0, 0, 4, 3}}));
    CHECK(!sound({.header = {DETAIL_VERSION, 65, 0, 0, 4, 3}, .models = 65}));
    CHECK(!sound({.header = {DETAIL_VERSION, 2, 0, 0, 4, 4}}));
    CHECK(!sound({.header = {DETAIL_VERSION, 2, 0, 0, 1u << 31, 2}}));
    CHECK(!sound({.header = {DETAIL_VERSION, 2, 0, 0, 0, 3}}));
    CHECK(!sound({.vertices = 0}) && !sound({.vertices = 4}) && !sound({.vertices = u32(-1)}));
    CHECK(!sound({.indices = 2}) && !sound({.indices = 6}));
    CHECK(!sound({.slots = 11}) && sound({.slots = 13}));
}

TEST(pieces, whoever_stands_is_near_what_is_near)
{
    CameraApproach approach = of_pieces();
    Fvector camera{10.f, 0.f, 0.f};
    u32 now = 1000;
    approach.look(camera, now);
    CHECK_NEAR(approach.nearest({110.f, 0.f, 0.f}), 100.f, 1e-3f);
    go(approach, camera, now, {0.f, 0.f, 0.f}, 2.f);
    CHECK_NEAR(approach.nearest({110.f, 0.f, 0.f}), 100.f, 1e-3f);
    CHECK_NEAR(approach.nearest({-90.f, 0.f, 0.f}), 100.f, 1e-3f);
}

TEST(pieces, whoever_drives_is_nearer_to_what_lies_ahead)
{
    CameraApproach approach = of_pieces();
    Fvector camera{};
    u32 now = 1000;
    approach.look(camera, now);
    go(approach, camera, now, {20.f, 0.f, 0.f}, 10.f);
    for (u32 piece = 0; piece < 40; ++piece)
        approach.came(now - 3000, now);

    // Three seconds of the way.
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {300.f, 0.f, 0.f})), 240.f, 1.f);
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {-300.f, 0.f, 0.f})), 300.f, 1e-2f);
    // What the way passes is as near as it passes it.
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {30.f, 0.f, 40.f})), 40.f, 1e-2f);

    // A turn back counts within two seconds.
    go(approach, camera, now, {-20.f, 0.f, 0.f}, 2.f);
    CHECK(approach.nearest(Fvector().add(camera, {-300.f, 0.f, 0.f})) < 245.f);
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {300.f, 0.f, 0.f})), 300.f, 1e-2f);
}

TEST(pieces, a_camera_set_down_elsewhere_goes_nowhere)
{
    CameraApproach approach = of_pieces();
    Fvector camera{};
    u32 now = 1000;
    approach.look(camera, now);
    go(approach, camera, now, {5.f, 0.f, 0.f}, 3.f);
    camera = {700.f, 0.f, 0.f};
    now += 125;
    approach.look(camera, now);
    CHECK_NEAR(approach.nearest({900.f, 0.f, 0.f}), 200.f, 1e-2f);
    CHECK_NEAR(approach.nearest({500.f, 0.f, 0.f}), 200.f, 1e-2f);
}

// However long a piece took, the way ahead is no longer than five seconds.
TEST(pieces, the_way_ahead_has_an_end)
{
    CameraApproach approach = of_pieces();
    Fvector camera{};
    u32 now = 100000;
    approach.look(camera, now);
    go(approach, camera, now, {10.f, 0.f, 0.f}, 10.f);
    for (u32 piece = 0; piece < 60; ++piece)
        approach.came(now - 60000, now);
    CHECK_NEAR(approach.nearest(Fvector().add(camera, {300.f, 0.f, 0.f})), 250.f, 1.f);
}

// Frame by frame at two hundred of them a second, with a texture on the screen a fifth of a second after it was asked for.
TEST(pieces, a_texture_is_asked_for_by_the_way_until_it_comes)
{
    CameraApproach approach = of_textures();
    Fvector camera{};
    u32 now = 5000;
    approach.look(camera, now);
    CHECK(!approach.moves());
    for (u32 frame = 0; frame < 600; ++frame)
    {
        now += 5;
        camera.x += 0.1f;
        approach.look(camera, now);
        if (frame % 10 == 0)
            approach.came(now - 200, now);
    }
    // Twenty metres a second: four metres of way.
    CHECK(approach.moves());
    CHECK_NEAR(_sqrt(approach.nearest_square(Fvector().add(camera, {8.f, 0.f, 0.f}))), 4.f, 0.05f);
    CHECK_NEAR(_sqrt(approach.nearest_square(Fvector().add(camera, {-8.f, 0.f, 0.f}))), 8.f, 1e-2f);
    // What is reached before it comes needs all it has.
    CHECK_NEAR(approach.nearest_square(Fvector().add(camera, {2.f, 0.f, 0.f})), 0.f, 1e-3f);

    // Whoever has stopped asks for nothing ahead within a few seconds, and whoever is set down elsewhere at once.
    CameraApproach stopped = approach;
    for (u32 frame = 0; frame < 600; ++frame)
        stopped.look(camera, now + frame * 5);
    CHECK(!stopped.moves());
    camera.x += 900.f;
    approach.look(camera, now + 5);
    CHECK(!approach.moves());
}
