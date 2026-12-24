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
#include <utility>

using namespace xray::render;

namespace
{
using ShaderFolder = std::map<std::string, std::string>;

// A file of the folder, as the renderer takes it into the scene.
gvk::shader::SceneShader taken(const ShaderFolder& folder, const char* path)
{
    gvk::shader::Sources sources([&folder](const std::string& name, std::string& text) {
        const auto file = folder.find(name);
        if (file != folder.end())
            text = file->second;
        return file != folder.end();
    });
    return gvk::shader::TakeIntoScene(path, folder.at(path), sources);
}

// A shader that includes nothing. False, and `out` is left as it is, when its own text is compiled.
bool wrapped(const char* source, std::string& out)
{
    gvk::shader::SceneShader shader = taken({ { "one.ps", source } }, "one.ps");
    if (shader.source.empty())
        return false;
    out = std::move(shader.source);
    return true;
}

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
}

TEST(output, a_shader_that_writes_light_is_left_alone)
{
    std::string out = "kept";
    CHECK(!wrapped("#pragma hlsl 2021\nfloat4 main() : SV_Target { return 1; }", out), "it states the scene's light");
    CHECK(!wrapped("f_deffer main(p2f I) { f_deffer o; return o; }", out), "a structure of another file");
    CHECK(!wrapped("struct f { float2 c : SV_Target; float4 d : SV_Target1; };\nf main(p2f I) { f o; return o; }", out),
        "the first target holds no colour");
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
    CHECK(has(out, "#include \"da_scene_output.h\"\n#line 1\n#include \"common.h\"\n"), "%s", out.c_str());
    CHECK(has(out, "float4 da_display_main( v2p I );"), "%s", out.c_str());
    CHECK(has(out, "float4 main( v2p I ) : SV_Target { return da_scene_output(da_display_main(I)); } float4 da_display_main( v2p I )\n{"),
        "%s", out.c_str());

    CHECK(wrapped("half4 main(void) : COLOR0 { return 0; }", out), "an empty list");
    CHECK(has(out, "da_scene_output(da_display_main())"), "%s", out.c_str());

    CHECK(wrapped("float4 main(float4 c[2] : COLOR0, // the tint\n in uint s : SV_SampleIndex, out float d : SV_Depth) : sv_target0 { }", out),
        "semantics, an array, a comment");
    CHECK(has(out, "da_scene_output(da_display_main(c, s, d))"), "%s", out.c_str());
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

TEST(output, the_first_of_several_targets_is_handed_over)
{
    // sky2.ps of the original game.
    std::string out;
    CHECK(wrapped("#include \"common.h\"\nstruct        _out\n{\n\tfloat4\tlow\t\t: SV_Target0;\n\tfloat4\thigh\t: SV_Target1;\n};\n"
                  "_out main( v2p I )\n{\n\t_out\t\t\to;\n\to.low        \t=\t\tsky.xyzz\t\t;\n\treturn        \to;\n}", out), "two targets");
    CHECK(has(out, "_out da_display_main( v2p I ); "), "%s", out.c_str());
    CHECK(has(out, "_out main( v2p I ) { _out da_display_out = da_display_main(I); "
                   "da_display_out.low = da_scene_output(da_display_out.low); return da_display_out; } _out da_display_main( v2p I )\n{"),
        "%s", out.c_str());

    CHECK(wrapped("struct mystruct { float x; };\nstruct f { float d : SV_Depth; half4 c : COLOR0; };\nf main(p2f I) { f o; return o; }", out),
        "the colour is not the first member");
    CHECK(has(out, "da_display_out.c = da_scene_output(da_display_out.c);"), "%s", out.c_str());

    // combine_1.ps of the original game.
    CHECK(wrapped("struct _out { float4 low : SV_Target0; float4 high : SV_Target1; };\n"
                  "_out main(p2f I) { _out o; tonemap(o.low, o.high, I.c, 1); return o; }", out), "the engine's light");
    CHECK(has(out, "da_display_out.low = da_scene_output_light(da_display_out.low);"), "%s", out.c_str());
}

TEST(output, the_file_of_the_entry_decides)
{
    const std::string display = "#include \"common.h\"\nfloat4 main( vf I ) : SV_Target\n{\n\treturn 1;\n}";
    const std::string light = "#pragma hlsl 2021\n#include \"common.h\"\nfloat4 main( vf I ) : SV_Target { return 1; }\n";
    const std::string common = "#pragma hlsl 2021\nstruct vf { float4 c : COLOR0; };\n";
    const std::string led = "float4 main( vf I ) : SV_Target { return da_scene_output(da_display_main(I)); } float4 da_display_main( vf I )\n{";

    // water_soft.ps of the original game.
    const char* soft = "#define\tNEED_SOFT_WATER\n#include \"Water.ps\"";
    gvk::shader::SceneShader shader = taken({ { "water_soft.ps", soft }, { "water.ps", display }, { "common.h", common } }, "water_soft.ps");
    CHECK(shader.display, "the original's water behind its own file");
    CHECK(shader.source.starts_with("#include \"da_scene_output.h\"\n#line 1\n#define\tNEED_SOFT_WATER\n#line 1 \"water.ps\"\n#include \"common.h\"\n"),
        "%s", shader.source.c_str());
    CHECK(has(shader.source, led.c_str()) && has(shader.source, "}\n#line 2 \"water_soft.ps\"\n"), "%s", shader.source.c_str());

    // A file of this game around a mod's.
    const char* hard = "#pragma hlsl 2021\n// Without the depth test.\n#undef USE_SOFT_PARTICLES\n#include \"particle.ps\"\nfloat after;\n";
    shader = taken({ { "particle_hard.ps", hard }, { "particle.ps", display }, { "common.h", common } }, "particle_hard.ps");
    CHECK(shader.display && has(shader.source, led.c_str()), "a mod's particle behind this game's file: %s", shader.source.c_str());
    CHECK(!has(shader.source, "#pragma hlsl 2021"), "the language is the entry's: %s", shader.source.c_str());
    CHECK(has(shader.source, "\n#line 5 \"particle_hard.ps\"\nfloat after;\n"), "%s", shader.source.c_str());

    // This game's entry, whoever includes it.
    shader = taken({ { "water_soft.ps", soft }, { "water.ps", light }, { "common.h", common } }, "water_soft.ps");
    CHECK(!shader.display && shader.source.empty(), "%s", shader.source.c_str());
    shader = taken({ { "particle_hard.ps", hard }, { "particle.ps", light }, { "common.h", common } }, "particle_hard.ps");
    CHECK(!shader.display && shader.source.empty(), "%s", shader.source.c_str());

    // One file further, and one that includes itself.
    shader = taken({ { "a.ps", "#include \"b.ps\"\n" }, { "b.ps", "#include \"a.ps\"\n#include \"b.ps\"\n#include \"c.ps\"\n" },
                       { "c.ps", display } }, "a.ps");
    CHECK(shader.display && has(shader.source, led.c_str()), "%s", shader.source.c_str());

    // A display's entry whose result cannot be handed over still says what it expects of the scene.
    shader = taken({ { "deffer_one.ps", "#include \"deffer.ps\"\n" }, { "deffer.ps", "f_deffer main(p2f I) { return pack(I); }" } }, "deffer_one.ps");
    CHECK(shader.display && shader.source.empty(), "%s", shader.source.c_str());
    CHECK(!taken({ { "none.ps", "#include \"common.h\"\n" }, { "common.h", common } }, "none.ps").display, "no entry");
}

TEST(output, a_shader_that_reads_the_scene_is_told_what_it_expects_there)
{
    const std::string samplers = "#pragma hlsl 2021\nTexture2D s_image; // used in various post-processing\n";
    const std::string old_samplers = "Texture2D\ts_image;\nuniform Texture2D sScene : register(t3);\n";

    // The final pass of a mod, its own file or one behind the wrapper of this game.
    const std::string final_pass = "#include \"common.h\"\nstruct c2_out\n{\n\tfloat4 Color : SV_Target;\n};\n"
                                   "c2_out main( v2p_aa_AA I )\n{\n\tc2_out o;\n\to.Color = s_image.Sample( smp, I.Tex0 );\n\treturn o;\n}\n";
    const char* distorted = "#pragma hlsl 2021\n#define USE_DISTORT\n#include \"combine_2_naa.ps\"\n";
    CHECK(taken({ { "combine_2_naa.ps", final_pass }, { "common.h", samplers } }, "combine_2_naa.ps").display, "a mod's final pass");
    CHECK(taken({ { "combine_2_naa_d.ps", distorted }, { "combine_2_naa.ps", final_pass }, { "common.h", samplers } }, "combine_2_naa_d.ps").display,
        "a mod's final pass behind this game's file");
    CHECK(!taken({ { "combine_2_naa_d.ps", "#define USE_DISTORT\n#include \"combine_2_naa.ps\"\n" },
                     { "combine_2_naa.ps", "#pragma hlsl 2021\n" + final_pass }, { "common.h", samplers } }, "combine_2_naa_d.ps").display,
        "this game's final pass behind a mod's file");

    // This game's water with a header that reads the scene: a mod's, this game's, and a mod's that reads none of it.
    const std::string water = "#pragma hlsl 2021\n#include \"common.h\"\n#include \"reflections.h\"\nfloat4 main( vf I ) : SV_Target { return mirror(I); }\n";
    const std::string mirror = "float4 mirror(vf I) { return s_image.SampleLevel(smp, I.tc, 0); }\n";
    gvk::shader::SceneShader shader = taken({ { "water.ps", water }, { "common.h", samplers }, { "reflections.h", mirror } }, "water.ps");
    CHECK(shader.display && has(shader.source, "return da_scene_output(da_display_main(I)); }"), "a mod's header: %s", shader.source.c_str());
    CHECK(shader.source.starts_with("#include \"da_scene_output.h\"\n#line 1\n") && !has(shader.source, "#pragma hlsl 2021"),
        "%s", shader.source.c_str());
    shader = taken({ { "water.ps", water }, { "common.h", samplers }, { "reflections.h", "#include \"march.h\"\n" }, { "march.h", mirror } }, "water.ps");
    CHECK(shader.display && !shader.source.empty(), "one file further: %s", shader.source.c_str());
    for (const std::string& header : { "#pragma hlsl 2021\n" + mirror, std::string("// s_image.Sample(smp, tc)\nfloat4 mirror(vf I) { return 0; }\n"),
             std::string("float4 mirror(vf I) { return s_image_low.Sample(smp, I.tc) + my_s_image[0]; }\n") })
    {
        shader = taken({ { "water.ps", water }, { "common.h", old_samplers }, { "reflections.h", header } }, "water.ps");
        CHECK(!shader.display && shader.source.empty(), "%s: %s", header.c_str(), shader.source.c_str());
    }
}

TEST(output, a_file_taken_out_of_its_folder_finds_what_it_includes)
{
    const gvk::shader::SceneShader shader = taken({ { "one.ps", "#include \"mod/two.ps\"\n" },
        { "mod/two.ps", "#include \"near.h\"\n#include \"common.h\"\n#include \"missing.h\"\nfloat4 main() : SV_Target { return 1; }\n" },
        { "mod/near.h", "" }, { "near.h", "" }, { "common.h", "" } }, "one.ps");
    CHECK(has(shader.source, "#line 1 \"mod/two.ps\"\n#include \"mod/near.h\"\n#include \"common.h\"\n#include \"missing.h\"\n"),
        "%s", shader.source.c_str());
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
