// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The way of a pixel to the display: which shaders are taken into the linear scene and how, the kind and the levels of
// the output, the curve of the highlights.
#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Backend/DisplayOutput.h"
#include "Layers/Vulkan/Render/SceneOutput.h"
#include "gvk_shader_display.h"
#include "gvk_shader_permutation.h"

#include "check.h"

#include <cmath>
#include <map>
#include <string>

using namespace xray::render;

namespace
{
gvk::shader::Sources folder(std::map<std::string, std::string> files)
{
    return gvk::shader::Sources([files = std::move(files)](const std::string& path, std::string& text) {
        const auto found = files.find(path);
        if (found == files.end())
            return false;
        text = found->second;
        return true;
    });
}

bool wrapped(const char* source, std::string& out) { return gvk::shader::TakeIntoScene(source, folder({}), out); }

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
}

TEST(output, a_shader_that_writes_light_is_left_alone)
{
    std::string out = "kept";
    CHECK(!wrapped("#pragma hlsl 2021\nfloat4 main() : SV_Target { return 1; }", out), "it states the scene's light");
    CHECK(!wrapped("#include \"common.h\"\nf_deffer main(p2f I) { f_deffer o; return o; }", out), "a structure of an include");
    CHECK(!wrapped("struct f { float d : SV_Depth; float2 v : SV_Target1; };\nf main(p2f I) { f o; return o; }", out), "no colour");
    CHECK(!wrapped("struct f {\n#ifdef A\nfloat4 a : SV_Target;\n#else\nfloat4 b : SV_Target;\n#endif\n};\nf main(p2f I) { f o; return o; }", out),
        "one target under two names");
    CHECK(!wrapped("float main() : SV_Target { return 1; }", out), "no colour");
    CHECK(!wrapped("float4 main() : SV_Depth { return 1; }", out), "no colour");
    CHECK(!wrapped("// float4 main() : SV_Target\nfloat4 other() { return 1; }", out), "a comment is no entry");
    CHECK(!wrapped("#define ENTRY float4 main() : SV_Target\nENTRY { return 1; }", out), "a directive is not read");
    CHECK(out == "kept", "the source is untouched");
}

TEST(output, a_display_shader_hands_its_colour_over)
{
    std::string out;
    CHECK(wrapped("#include \"common.h\"\nstruct v2p { float2 tc : TEXCOORD0; };\nfloat4 main( v2p I ) : SV_Target\n{\n\treturn I.tc.xyxy;\n}\n",
              out), "one colour");
    CHECK(out.starts_with("#define DA_SCENE_DISPLAYED\n#line 1\n#include \"da_scene_output.h\"\n#line 1\n#include \"common.h\"\n"),
        "%s", out.c_str());
    CHECK(has(out, "float4 da_display_main( v2p I );"), "%s", out.c_str());
    CHECK(has(out, "float4 main( v2p I ) : SV_Target { return da_scene_output(da_display_main(I)); } float4 da_display_main( v2p I )\n{"),
        "%s", out.c_str());
    std::string in_place = "float4 main(p2f I) : SV_Target { return 0; }";
    CHECK(gvk::shader::TakeIntoScene(in_place, folder({}), in_place) && has(in_place, "da_scene_output("), "%s", in_place.c_str());

    CHECK(wrapped("half4 main(void) : COLOR0 { return 0; }", out), "an empty list");
    CHECK(has(out, "da_scene_output(da_display_main())"), "%s", out.c_str());

    CHECK(wrapped("float4 main(float4 c[2] : COLOR0, // the tint\n in uint s : SV_SampleIndex, out float d : SV_Depth) : sv_target0 { }", out),
        "semantics, an array, a comment");
    CHECK(has(out, "da_scene_output(da_display_main(c, s, d))"), "%s", out.c_str());
}

TEST(output, the_first_of_several_targets_is_converted)
{
    std::string out;
    CHECK(wrapped("struct v2p { float4 factor : COLOR0; };\nstruct _out\n{\n\tfloat4\tlow\t: SV_Target0;\n\tfloat4\thigh\t: SV_Target1;\n};\n"
                  "_out main(v2p I)\n{\n\t_out o;\n\to.low = I.factor;\n\to.high = o.low / 7;\n\treturn o;\n}\n", out), "the original's dome");
    CHECK(has(out, "_out da_display_main(v2p I); \n_out main(v2p I) { _out da_display_out = da_display_main(I); "
                   "da_display_out.low = da_scene_output(da_display_out.low); return da_display_out; } _out da_display_main(v2p I)\n{"),
        "%s", out.c_str());

    CHECK(wrapped("struct _out {\n#ifdef A\n half4 low : COLOR;\n#else\n half4 low : COLOR0;\n#endif\n};\n"
                  "_out main(v2p I) { _out o; tonemap(o.low, high, I.c, 1); return o; }", out), "a member in branches, light from the engine");
    CHECK(has(out, "da_display_out.low = da_scene_output_light(da_display_out.low);"), "%s", out.c_str());
}

TEST(output, every_branch_of_a_display_shader_is_converted)
{
    std::string out;
    CHECK(wrapped("float4 tint;\n#ifdef A\nfloat4 main(p2f I) : SV_Target\n#else\nfloat4 main(p2f I, uint s : SV_SampleIndex) : SV_Target\n"
                  "#endif\n{\n\treturn tint;\n}\n", out), "two entries of one body");
    CHECK(has(out, "#ifdef A\nfloat4 da_display_main(p2f I);"), "%s", out.c_str());
    CHECK(has(out, "da_display_main(I)); } float4 da_display_main(p2f I)\n#else\n"), "%s", out.c_str());
    CHECK(has(out, "da_display_main(I, s)); } float4 da_display_main(p2f I, uint s : SV_SampleIndex)\n#endif\n{"), "%s", out.c_str());

    CHECK(!wrapped("float4 main(p2f I\n#ifdef A\n, uint s : SV_SampleIndex\n#endif\n) : SV_Target { return 0; }", out),
        "a list with a directive in it cannot be handed on");
}

TEST(output, the_file_with_the_entry_decides)
{
    using gvk::shader::StatesLight;
    using gvk::shader::TakeIntoScene;
    const std::string ours = "#pragma hlsl 2021\nfloat4 main(p2f I) : SV_Target { return 1; }\n";
    const std::string theirs = "#include \"common.h\"\nfloat4 main(p2f I) : SV_Target { return 0; }\n";
    std::string out = "kept";

    // The original's setup of a shader the game replaced, and the game's setup of a shader a mod replaced.
    const char* old_setup = "#define USE_DISTORT\n\n#include \"combine_2_NAA.ps\"\n";
    const char* new_setup = "#pragma hlsl 2021\n#define PARTICLE_ADD\n#include \"particle.ps\"\nfloat4 more;\n";
    CHECK(StatesLight(old_setup, folder({ { "combine_2_naa.ps", ours } })), "the game's own shader");
    CHECK(!TakeIntoScene(old_setup, folder({ { "combine_2_naa.ps", ours } }), out) && out == "kept", "nothing to convert");
    CHECK(StatesLight(new_setup, folder({ { "particle.ps", ours } })), "both of the game");
    CHECK(!StatesLight(old_setup, folder({ { "combine_2_naa.ps", theirs } })), "a mod's");
    CHECK(!StatesLight(new_setup, folder({ { "particle.ps", theirs } })), "a mod's behind the game's setup");

    CHECK(TakeIntoScene(new_setup, folder({ { "particle.ps", theirs } }), out), "it writes a display's colour");
    CHECK(!has(out, "hlsl 2021"), "the language is the mod's: %s", out.c_str());
    // What it includes knows from its first line that the scene it reads is in a display's colours.
    CHECK(out.starts_with("#define DA_SCENE_DISPLAYED\n#line 1\n"), "%s", out.c_str());
    CHECK(has(out, "#define PARTICLE_ADD\n#include \"da_scene_output.h\"\n#line 1\n#include \"common.h\"\n"), "%s", out.c_str());
    CHECK(has(out, "return da_scene_output(da_display_main(I)); }"), "%s", out.c_str());
    CHECK(has(out, "\n#line 4\nfloat4 more;\n") && !has(out, "particle.ps"), "%s", out.c_str());

    // One setup over another, a file that is not there, a circle.
    CHECK(TakeIntoScene("#include \"a.ps\"\n", folder({ { "a.ps", "#include \"b.ps\"\n" }, { "b.ps", theirs } }), out), "two deep");
    CHECK(!TakeIntoScene(new_setup, folder({}), out) && StatesLight(new_setup, folder({})), "at its own word");
    CHECK(!TakeIntoScene("#include \"a.ps\"\n", folder({ { "a.ps", "#include \"a.ps\"\n" } }), out), "no entry");

    // A header's line, or a helper's, says nothing of the shader that includes it.
    const std::string with_helper = "#include \"ssao.ps\"\n" + theirs;
    CHECK(!StatesLight(with_helper, folder({ { "ssao.ps", "#pragma hlsl 2021\nfloat ao() { return 1; }\n" } })), "its own entry");
}

TEST(output, a_header_that_reads_the_scene_decides_what_the_shader_reads)
{
    using gvk::shader::StatesLight;
    using gvk::shader::TakeIntoScene;
    const std::string water = "#pragma hlsl 2021\n#include \"common.h\"\n#include \"OGSE_Reflections.h\"\n"
                              "float4 main(p2f I) : SV_Target { return float4(mirror(I.tc), 1); }\n";
    const std::string reads = "float3 mirror(float2 uv) { return s_image.SampleLevel(smp_rtlinear, uv, 0).rgb; }\n";
    const auto with = [](const std::string& header) {
        return folder({ { "common.h", "Texture2D s_image;\nTexture2D sScene : register(t1);\n" }, { "ogse_reflections.h", header } });
    };
    std::string out = "kept";
    CHECK(StatesLight(water, with("#pragma hlsl 2021\n" + reads)), "the game's own header");
    CHECK(!TakeIntoScene(water, with("#pragma hlsl 2021\n" + reads), out) && out == "kept", "nothing to tell it");

    CHECK(!StatesLight(water, with(reads)), "a mod's header in its place");
    CHECK(TakeIntoScene(water, with(reads), out), "what it includes is told");
    CHECK(out == "#define DA_SCENE_DISPLAYED\n#line 1\n" + water, "the entry writes its light as before: %s", out.c_str());
    CHECK(!StatesLight(water, folder({ { "common.h", "#include \"shared\\more.h\"\n" }, { "shared/more.h", reads } })), "behind another");
    CHECK(!StatesLight(water, with("float4 traced(int3 at) { return s_rt_refl.Load(at); }\n")), "what the rays found of the scene");

    for (const char* header : { "Texture2D s_image;\n", "// s_image.Load(0)\n", "float2 s_image_size() { return 1; }\n",
             "float3 my_s_image(float3 c) { return c; }\n" })
        CHECK(StatesLight(water, with(header)), "%s", header);

    // A display's entry beside one of light: the picture is one for both.
    CHECK(!StatesLight("#include \"a.ps\"\n#include \"b.ps\"\n",
              folder({ { "a.ps", "#pragma hlsl 2021\nfloat4 main() : SV_Target { return 1; }\n" },
                  { "b.ps", "float4 main() : SV_Target { return 0; }\n" } })), "two setups in one");
}

TEST(output, a_shader_that_takes_its_light_from_the_engine_is_not_led_back)
{
    std::string out;
    CHECK(wrapped("float4 main(p2f I) : SV_Target\n{\n\tfloat4 low, high;\n\ttonemap (low, high, I.c, 1);\n\treturn low;\n}\n", out),
        "it states no light");
    CHECK(has(out, "return da_scene_output_light(da_display_main(I)); }"), "%s", out.c_str());

    // The name in a comment, in a longer one, or defined by the shader itself: the colour is a display's.
    for (const char* source : { "// tonemap(low)\nfloat4 main(p2f I) : SV_Target { return 0; }",
             "float4 main(p2f I) : SV_Target { return my_tonemap(I.c) + s_tonemap.Load(0); }",
             "float3 tonemap(float3 c) { return c / (1 + c); }\nfloat4 main(p2f I) : SV_Target { return float4(tonemap(I.c), 1); }",
             "#define tonemap(c) saturate(c)\nfloat4 main(p2f I) : SV_Target { return tonemap(I.c); }" })
    {
        CHECK(wrapped(source, out), "%s", source);
        CHECK(has(out, "return da_scene_output(da_display_main(I)); }"), "%s", out.c_str());
    }
}

TEST(output, only_the_scenes_target_takes_light)
{
    using scene_output::into_scene;
    static const char views[2]{};
    const auto* scene = reinterpret_cast<const gvk::RenderTargetView*>(&views[0]);
    const auto* own = reinterpret_cast<const gvk::RenderTargetView*>(&views[1]);
    CHECK(into_scene(scene, scene), "the scene's target");
    CHECK(!into_scene(own, scene), "a pass's own target: unchanged");
    CHECK(!into_scene(nullptr, scene), "depth alone");
    CHECK(!into_scene(scene, nullptr) && !into_scene(nullptr, nullptr), "no stage is open");
}

TEST(output, a_share_is_not_light)
{
    using scene_output::takes_share;
    CHECK(!takes_share(gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ZERO), "drawn over");
    CHECK(!takes_share(gvk::LEGACY_BLEND_SRCALPHA, gvk::LEGACY_BLEND_INVSRCALPHA), "blended");
    CHECK(!takes_share(gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_ONE), "added");
    CHECK(takes_share(gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_ZERO), "multiplied");
    CHECK(takes_share(gvk::LEGACY_BLEND_DESTCOLOR, gvk::LEGACY_BLEND_SRCCOLOR), "multiplied by two");
    CHECK(takes_share(gvk::LEGACY_BLEND_ONE, gvk::LEGACY_BLEND_INVSRCCOLOR), "screened");
}

TEST(output, the_display_decides_what_it_is_given)
{
    using namespace display_output;
    const Display sdr{ false, 200.f, 800.f };
    const Display hdr{ true, 200.f, 800.f };
    for (const Kind wanted : { Kind::SDR, Kind::HDR10, Kind::ScRGB })
    {
        CHECK(Choose(wanted, sdr, false) == Kind::SDR, "%s without an HDR display", Name(wanted));
        CHECK(Choose(wanted, hdr, false) == wanted, "%s on an HDR display", Name(wanted));
    }
    CHECK(Choose(Kind::ScRGB, hdr, true) == Kind::HDR10, "DLSS frame generation takes no scRGB");
    CHECK(Choose(Kind::HDR10, hdr, true) == Kind::HDR10, "it takes HDR10");
    CHECK(Choose(Kind::SDR, hdr, true) == Kind::SDR, "it turns no HDR on");
}

TEST(output, the_levels_are_the_players_or_the_displays)
{
    using namespace display_output;
    const Display display{ true, 200.f, 800.f };
    Levels levels = ChooseLevels(0.f, 0.f, display);
    CHECK(levels.paper_nits == 200.f && levels.peak_nits == 800.f, "the display's: %f, %f", levels.paper_nits, levels.peak_nits);
    levels = ChooseLevels(120.f, 1500.f, display);
    CHECK(levels.paper_nits == 120.f && levels.peak_nits == 1500.f, "the player's: %f, %f", levels.paper_nits, levels.peak_nits);
    levels = ChooseLevels(300.f, 250.f, display);
    CHECK(levels.peak_nits == levels.paper_nits, "nothing is darker than white: %f, %f", levels.paper_nits, levels.peak_nits);
    levels = ChooseLevels(5.f, 0.f, display);
    CHECK(levels.paper_nits == 80.f, "white stays readable: %f", levels.paper_nits);
}

TEST(output, the_highlights_leave_the_film_curve_at_its_own_slope)
{
    using namespace display_output;
    CHECK(WhiteTone(Kind::SDR, { 200.f, 800.f }) == 1.f, "an sRGB picture ends at 1");
    CHECK(WhiteTone(Kind::HDR10, { 200.f, 200.f }) == 1.f, "so does an HDR one without headroom");

    // ACESFilm of sweetfx.h, as the light a display makes of its code.
    const auto light = [](double x) {
        return std::pow((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 2.2);
    };
    const double slope = (light(1.0) - light(0.999)) / 0.001;
    // At twice the paper white, white is reached where that slope makes half of it more.
    const double stated = 0.5 / (WhiteTone(Kind::HDR10, { 200.f, 400.f }) - 1.0);
    CHECK(std::abs(slope - stated) < 0.002, "the curve's %f, stated %f", slope, stated);
}
