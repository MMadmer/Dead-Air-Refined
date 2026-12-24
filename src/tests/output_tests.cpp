// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Render/SceneOutput.h"

#include "check.h"

using namespace xray::render;

namespace
{
bool wrapped(const char* source, xr_string& out) { return scene_output::wrap(source, out); }

bool has(const xr_string& text, const char* part) { return text.find(part) != xr_string::npos; }
}

TEST(output, a_shader_that_writes_light_is_left_alone)
{
    xr_string out = "kept";
    CHECK(!wrapped("#pragma hlsl 2021\nfloat4 main() : SV_Target { return 1; }", out), "it states the scene's light");
    CHECK(!wrapped("struct f { float4 c : SV_Target; };\nf main(p2f I) { f o; return o; }", out), "several targets");
    CHECK(!wrapped("float main() : SV_Target { return 1; }", out), "no colour");
    CHECK(!wrapped("float4 main() : SV_Depth { return 1; }", out), "no colour");
    CHECK(!wrapped("// float4 main() : SV_Target\nfloat4 other() { return 1; }", out), "a comment is no entry");
    CHECK(!wrapped("#define ENTRY float4 main() : SV_Target\nENTRY { return 1; }", out), "a directive is not read");
    CHECK(out == "kept", "the source is untouched");
}

TEST(output, a_display_shader_hands_its_colour_over)
{
    xr_string out;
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
    xr_string out;
    CHECK(wrapped("float4 tint;\n#ifdef A\nfloat4 main(p2f I) : SV_Target\n#else\nfloat4 main(p2f I, uint s : SV_SampleIndex) : SV_Target\n"
                  "#endif\n{\n\treturn tint;\n}\n", out), "two entries of one body");
    CHECK(has(out, "#ifdef A\nfloat4 da_display_main(p2f I);"), "%s", out.c_str());
    CHECK(has(out, "da_display_main(I)); } float4 da_display_main(p2f I)\n#else\n"), "%s", out.c_str());
    CHECK(has(out, "da_display_main(I, s)); } float4 da_display_main(p2f I, uint s : SV_SampleIndex)\n#endif\n{"), "%s", out.c_str());

    CHECK(!wrapped("float4 main(p2f I\n#ifdef A\n, uint s : SV_SampleIndex\n#endif\n) : SV_Target { return 0; }", out),
        "a list with a directive in it cannot be handed on");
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
