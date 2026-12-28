// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The rules of a module's formats that more than one program implements, each held to the cases of src/tests/data/rules: the pages
// a module may name, the order of its files, what of its code works with the network, the names of overlay.things, fog profiles,
// patches and the inheritance they follow, the exact cut of a triangle, the buttons of a PDA interface.
#include "xrCore/stdafx.h"

#include "xrCore/Text/CodePage.h"
#include "xrCore/XMS/xms_core.h"
#include "xrCore/XMS/xms_cut_clip.h"
#include "xrCore/XMS/xms_level_things.h"
#include "xrCore/XMS/xms_ltx.h"
#include "xrCore/XMS/xms_ltxp.h"
#include "xrCore/XMS/xms_netrule.h"
#include "xrInterface/Views/Pda/PdaButton.h"

#include "rule_cases.h"

#include <algorithm>
#include <memory>
#include <optional>

using Net::Json;

namespace
{
// Applies the text of a patch as a module's at this layer.
void patch(CInifile& ini, const std::string& text, const u16 layer)
{
    xr_vector<XMS::LtxDirective> directives;
    XMS::ParseLtxp(text.c_str(), text.size(), directives);
    xr_vector<const XMS::LtxDirective*> list;
    for (const XMS::LtxDirective& directive : directives)
        list.push_back(&directive);
    XMS::DirectiveCounts counts;
    XMS::ApplyDirectives(ini, list.data(), list.size(), "module", layer, false, counts);
}

std::unique_ptr<CInifile> config(std::string text)
{
    IReader reader(text.data(), text.size());
    return std::make_unique<CInifile>(&reader, "");
}

char letter(const Json& row, const std::string_view key)
{
    const std::string& text = row.Text(key);
    return text.empty() ? '\0' : text.front();
}

// What a triangle covers seen from above, positive for one winding.
double area(const float (&a)[3], const float (&b)[3], const float (&c)[3])
{
    return 0.5 * (double(b[2] - a[2]) * (c[0] - a[0]) - double(b[0] - a[0]) * (c[2] - a[2]));
}
} // namespace

TEST(rules, a_link_leads_to_a_page_of_its_service)
{
    for (const Json& row : tests::rule_cases("links"))
    {
        std::optional<XMS::LinkKind> kind;
        for (size_t i = 0; i < XMS::LinkKinds; ++i)
            if (row.Text("on") == XMS::LinkKey(XMS::LinkKind(i)))
                kind = XMS::LinkKind(i);
        CHECK(kind && XMS::ValidLink(*kind, row.Text("url").c_str()) == row.Bool("page"), "%s: %s", row.Text("on").c_str(), row.Text("url").c_str());
    }
}

TEST(rules, a_modules_files_have_one_order)
{
    for (const Json& row : tests::rule_cases("file_order"))
    {
        std::vector<xr_string> paths;
        for (const Json& path : row.Find("in_order")->Items())
            paths.push_back(Utf8ToPage(path.Text()));
        for (size_t i = 0; i < paths.size(); ++i)
            for (size_t k = 0; k < paths.size(); ++k)
                CHECK(XMS::PathOrderLess(paths[i], paths[k]) == (i < k), "%s and %s", paths[i].c_str(), paths[k].c_str());
    }
}

TEST(rules, code_that_works_with_the_network)
{
    for (const Json& row : tests::rule_cases("network"))
    {
        unsigned line = 0;
        const bool uses = XMS::NetRule::UsesNetwork(row.Text("code").c_str(), &line);
        CHECK((uses ? line : 0) == row.Unsigned("line"), "[%s] answered line %u", row.Text("code").c_str(), uses ? line : 0);
    }
}

TEST(rules, a_name_in_a_levels_things)
{
    for (const Json& row : tests::rule_cases("level_names"))
    {
        const char* const text = row.Text("text").c_str();
        CHECK(XMS::PlainThingName(text) == row.Bool("name"), "[%s] as a name", text);
        CHECK(XMS::PlainThingFile(text) == row.Bool("file"), "[%s] as a file", text);
    }
}

TEST(rules, a_fog_profile_says_all_its_loader_reads)
{
    for (const Json& row : tests::rule_cases("fog_profiles"))
    {
        const std::string& lacks = row.Text("lacks");
        xr_string why;
        CHECK(XMS::FogProfileReads(*config(row.Text("config")), why) == lacks.empty() && why.find(lacks.c_str()) != xr_string::npos,
            "[%s] answered [%s]", row.Text("config").c_str(), why.c_str());
    }
}

TEST(rules, a_config_after_the_patches_of_modules)
{
    for (const Json& row : tests::rule_cases("patches"))
    {
        const char* const says = row.Text("says").c_str();
        const std::unique_ptr<CInifile> ini = config("");
        patch(*ini, row.Text("config"), 0);
        u16 layer = 0;
        for (const Json& text : row.Find("patches")->Items())
            patch(*ini, text.Text(), ++layer);

        for (const auto& [section, keys] : row.Find("gives")->Members())
        {
            const bool there = ini->section_exist(section.c_str());
            CHECK(there != keys.Is(Json::Type::Null), "%s: [%s]", says, section.c_str());
            for (const auto& [key, value] : keys.Members())
            {
                const bool has = there && ini->line_exist(section.c_str(), key.c_str());
                CHECK(has != value.Is(Json::Type::Null), "%s: %s of [%s]", says, key.c_str(), section.c_str());
                if (has)
                    CHECK(value.Text() == ini->r_string(section.c_str(), key.c_str()), "%s: %s of [%s] is %s", says, key.c_str(), section.c_str(),
                        ini->r_string(section.c_str(), key.c_str()));
            }
        }
    }
}

TEST(rules, the_exact_cut_of_a_triangle)
{
    for (const Json& row : tests::rule_cases("level_cuts"))
    {
        const char* const says = row.Text("says").c_str();
        const Json& box = *row.Find("region");
        const std::vector<float> centre = tests::numbers(box.Find("centre")), half = tests::numbers(box.Find("half")),
                                 heights = tests::numbers(box.Find("heights"));
        const auto number = [&box](const char* key) { return float(box.Number(key).value_or(0.)); };
        const XMS::Cut::Region region{int(number("kind")), {centre[0], centre[1], centre[2]}, {half[0], half[1], half[2]}, number("yaw"),
            number("tolerance"), unsigned(number("columns")), unsigned(number("rows")), heights.data()};
        float points[3][3];
        for (size_t i = 0; i < 3; ++i)
            std::ranges::copy(tests::numbers(&row.Find("triangle")->Items()[i]), points[i]);

        XMS::Cut::Result out;
        const bool replaced = XMS::Cut::ClipTriangle(region, points[0], points[1], points[2], out);
        const std::optional<uint64_t> triangles = row.Unsigned("gives");
        CHECK(replaced == triangles.has_value() && (!replaced || unsigned(out.triangles) == *triangles), "%s: %d triangle(s)", says, replaced ? out.triangles : -1);

        const double whole = area(points[0], points[1], points[2]);
        double left = replaced ? 0. : std::abs(whole);
        for (int i = 0; replaced && i < out.triangles; ++i)
        {
            float corners[3][3]{};
            for (int corner = 0; corner < 3; ++corner)
                for (int axis = 0; axis < 3; ++axis)
                    for (int of = 0; of < 3; ++of)
                        corners[corner][axis] += points[of][axis] * out.weights[out.indices[i][corner]][of];
            const double part = area(corners[0], corners[1], corners[2]);
            CHECK((part > 0.) == (whole > 0.), "%s: the winding of triangle %d", says, i);
            left += std::abs(part);
        }
        CHECK_NEAR(left, row.Number("area").value_or(-1.), 1e-4, "%s: the area left", says);
    }
}

TEST(rules, a_button_of_a_pda_interface)
{
    for (const Json& row : tests::rule_cases("pda_buttons"))
    {
        const std::vector<float> size = tests::numbers(row.Find("size"));
        const std::optional<double> icon = row.Number("icon");
        const bool caption = row.Bool("caption");
        const PdaButton::Place place = PdaButton::place(
            {size[0], size[1], float(icon.value_or(0.)), icon.has_value(), caption, letter(row, "align"), letter(row, "valign")});
        const auto at = [&row, &size](const char* what, const PdaButton::Box& box)
        {
            const std::vector<float> is{box.left, box.top, box.right, box.bottom};
            CHECK(is == tests::numbers(row.Find(what)), "%s of %gx%g is %g %g %g %g", what, size[0], size[1], is[0], is[1], is[2], is[3]);
        };
        if (icon)
            at("icon_at", place.icon);
        if (caption)
            at("caption_at", place.caption);
        CHECK(place.stacked == row.Bool("stacked"));
    }
}
