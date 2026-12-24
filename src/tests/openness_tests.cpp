// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The maps of openness (env/Openness.h) over levels of the game, held to rays cast into the same collision from the
// places people walk.
#include "xrEngine/stdafx.h"

#include "xrAICore/Navigation/level_graph.h"
#include "xrEngine/env/Openness.h"

#include "check.h"
#include "level_collision.h"

#include <algorithm>
#include <array>
#include <format>
#include <string>

namespace
{
using Kind = env::OpennessSource::Kind;

constexpr const char* Levels[] = {"l01_escape", "l05_bar", "zaton", "pripyat", "l03u_agr_underground"};
constexpr u32 Points = 4000; // of each

// A level's static collision, and what its materials do to what falls and blows.
struct Collision : tests::LevelCollision
{
    xr_vector<Kind> kinds;

    bool load(const std::string& level, const tests::LevelMaterials& materials)
    {
        if (!LevelCollision::load(level, materials))
            return false;
        kinds.reserve(flags.size());
        for (const u32 material : flags)
            kinds.push_back(!(material & SGameMtl::flPassable) ? Kind::solid :
                    material & SGameMtl::flLiquid              ? Kind::nothing :
                                                                 Kind::crown);
        return true;
    }

    // Whether a ray meets anything of the kind.
    bool meets(const Fvector& from, const Fvector& along, float range, Kind kind) const
    {
        static thread_local CDB::COLLIDER collider;
        collider.ray_query(CDB::OPT_CULL, &model, from, along, range);
        return std::any_of(collider.r_begin(), collider.r_begin() + collider.r_count(), [&](const CDB::RESULT& hit) {
            const u32 material = model.get_tris()[hit.id].face.material;
            return (material < kinds.size() ? kinds[material] : Kind::solid) == kind;
        });
    }
};

// Places of a level's AI map, the same on every run.
xr_vector<Fvector> places_of(const std::string& level)
{
    const CLevelGraph graph((std::string(FS.get_path("$game_data$")->m_Path) + "levels\\" + level + "\\").c_str());
    tests::Random random{11};
    xr_vector<Fvector> places(Points);
    for (Fvector& place : places)
        place = graph.vertex_position(random.below(graph.header().vertex_count()));
    return places;
}

// The rays that ask whether a place is out of the wind: up through the level, and against the wind as far as the map looks.
constexpr float ray_from = 0.8f, ray_upwind = 12.f;
constexpr float in_the_lee = 0.35f;

struct Answers
{
    u32 count{};
    double map{};
    u32 alike{}, far_off{};
};
} // namespace

TEST(openness, holds_to_rays_over_the_levels)
{
    if (!tests::mount_game())
        return;
    tests::LevelMaterials materials;
    if (!materials.load())
        return tests::skip("the game has no materials");

    u32 levels = 0;
    for (const char* level : Levels)
    {
        Collision collision;
        if (!collision.load(level, materials))
            continue;
        ++levels;
        env::OpennessMap map;
        tests::Stopwatch bake;
        map.Bake({collision.model.get_verts(), collision.model.get_tris(), u32(collision.model.get_tris_count()), collision.bounds, collision.kinds});
        const double bake_ms = bake.ms();
        CHECK(map.Valid(), "%s", level);
        env::OpennessFrame open;
        open.map = &map;

        const xr_vector<Fvector> places = places_of(level);
        tests::Random random{23};
        xr_vector<float> headings(places.size());
        for (float& heading : headings)
            heading = random(0.f, PI_MUL_2);

        // By what the rays say: under a roof, in the lee, in the open; and which of the open ones stand under leaves.
        enum { roofed, lee, clear, leaves, answers };
        std::array<Answers, answers> said{};
        double error = 0.;
        for (size_t i = 0; i < places.size(); ++i)
        {
            const Fvector from = Fvector().add(places[i], Fvector{0.f, ray_from, 0.f});
            const Fvector upwind{-_sin(headings[i]), 0.f, -_cos(headings[i])};
            const float up = collision.bounds.vMax.y - from.y + 1.f;
            const bool roof = collision.meets(from, {0.f, 1.f, 0.f}, up, Kind::solid);
            const bool wall = !roof && collision.meets(from, upwind, ray_upwind, Kind::solid);
            const bool crown = !roof && collision.meets(from, {0.f, 1.f, 0.f}, up, Kind::crown);
            const float wind = open.Wind(places[i], headings[i]);
            const int what = roof ? roofed : crown ? leaves : wall ? lee : clear;
            const float ray = roof ? 0.f : wall ? in_the_lee : 1.f;
            Answers& answer = said[what];
            ++answer.count;
            answer.map += wind;
            answer.alike += what == leaves ? wind < 0.5f : what == roofed ? wind < 0.5f * in_the_lee : _abs(wind - ray) < 0.5f * (1.f - in_the_lee);
            if (what != leaves)
            {
                error += _abs(wind - ray);
                answer.far_off += _abs(wind - ray) > 0.55f;
            }
        }

        // What a question costs beside two rays that stop at the first thing they meet.
        tests::Stopwatch by_rays;
        u32 kept = 0;
        for (size_t i = 0; i < places.size(); ++i)
        {
            static thread_local CDB::COLLIDER collider;
            const Fvector from = Fvector().add(places[i], Fvector{0.f, ray_from, 0.f});
            collider.ray_query(CDB::OPT_ONLYFIRST | CDB::OPT_CULL, &collision.model, from, {0.f, 1.f, 0.f}, 35.f);
            if (!collider.r_count())
                collider.ray_query(CDB::OPT_ONLYFIRST | CDB::OPT_CULL, &collision.model, from,
                    {-_sin(headings[i]), 0.f, -_cos(headings[i])}, ray_upwind);
            kept += u32(collider.r_count());
        }
        const double ray_ns = by_rays.ms() * 1e6 / double(places.size());
        tests::Stopwatch by_map;
        float sum = 0.f;
        for (size_t i = 0; i < places.size(); ++i)
            sum += open.Wind(places[i], headings[i]);
        const double map_ns = by_map.ms() * 1e6 / double(places.size());

        const auto part = [&](int what) {
            const Answers& a = said[what];
            return a.count ? std::format("{} ({:.1f} % alike, {:.1f} % far off, {:.2f})", a.count, 100. * a.alike / a.count, 100. * a.far_off / a.count, a.map / a.count) : std::string("0");
        };
        const u32 weighed = std::max(1u, u32(places.size()) - said[leaves].count);
        printf("        %s: %u triangles, baked in %.0f ms, %.2f m a texel, %.1f MB\n"
               "          under a roof %s; in the lee %s; in the open %s; under leaves %s\n"
               "          mean error %.3f; a question %.0f ns, two rays %.0f ns (%u, %.0f)\n",
            level, u32(collision.model.get_tris_count()), bake_ms, map.texel,
            double(map.roof.size() * sizeof(map.roof[0]) + map.blocks.size() * sizeof(map.blocks[0])) / 1048576., part(roofed).c_str(),
            part(lee).c_str(), part(clear).c_str(), part(leaves).c_str(), error / weighed, map_ns, ray_ns, kept, sum);

        // A map keeps one roof and one wall a texel, so a storey between and a wall's edge may read otherwise.
        CHECK(said[roofed].count < 100 || said[roofed].alike > said[roofed].count * 0.9, "%s under a roof", level);
        CHECK(said[clear].count < 100 || said[clear].alike > said[clear].count * 0.8, "%s in the open", level);
        CHECK(error / weighed < 0.15, "%s: %.3f", level, error / weighed);
    }
    if (!levels)
        tests::skip("the game has none of the levels");
}
