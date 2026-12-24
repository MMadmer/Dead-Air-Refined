// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The permutations of the renderer's shaders (gvk_shader_permutation.h, gvk_shader_options.h): what a shader is known by in
// the caches, the pack a release brings and the list of what goes into it.

#include "gvk_shader_options.h"

#include "check.h"

#include <algorithm>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace gvk::shader;

namespace
{
using Files = std::map<std::string, std::string>;

Sources sources_of(const Files& files)
{
    return Sources([&files](const std::string& path, std::string& text) {
        const auto found = files.find(path);
        if (found == files.end())
            return false;
        text = found->second;
        return true;
    });
}

constexpr std::string_view k_pixel = "#include \"common.h\"\n"
                                     "float4 main() : SV_Target { return VALUE; }\n";

Permutation pixel(std::vector<Definition> defines = {})
{
    return {.path = "test.ps", .source = k_pixel, .target = "ps_5_0", .defines = std::move(defines)};
}

uint64_t key(const Files& files, const Permutation& permutation, const Session& session = {})
{
    Sources sources = sources_of(files);
    return KeyOf(session, sources, permutation).whole();
}

const Files k_common{{"common.h", "#ifdef USE_DOF\n#define VALUE 1\n#else\n#define VALUE 0\n#endif\n"}};

bool defined(const DeclaredPermutation& permutation, std::string_view name, std::string_view value)
{
    return std::ranges::any_of(permutation.defines, [&](const Definition& d) { return d.name == name && d.value == value; });
}
} // namespace

TEST(shaders, a_file_is_read_without_its_comments)
{
    const SourceFile file = ScanSource("// #include \"no.h\" USE_LINE\n"
                                       "  #  include <dx11/some.h> // the rest\n"
                                       "/* USE_BLOCK\n#include \"never.h\"\n*/ float a = 1.0f; #include \"midline.h\"\n"
                                       "#if defined(USE_IF)\n"
                                       "#include \"last.h\"");
    CHECK(file.includes == (std::vector<std::string>{"dx11/some.h", "last.h"}), "%zu includes", file.includes.size());
    CHECK(file.names("USE_IF"));
    CHECK(file.names("a"));
    CHECK(!file.names("USE_LINE"));
    CHECK(!file.names("USE_BLOCK"));
    CHECK(!file.names("f"), "the end of a number is no word");
}

TEST(shaders, a_path_is_spelled_one_way)
{
    CHECK(SourcePath("DX11\\Tess.hs") == "dx11/tess.hs");
    CHECK(SourcePath("./rt/../common.h") == "common.h");
    CHECK(SourcePath("../../common.h") == "common.h");
}

TEST(shaders, an_include_is_looked_for_beside_the_file_and_then_in_the_shader_folder)
{
    const Files files{{"rt/near.h", "NEAR"}, {"near.h", "FAR"}, {"common.h", "#include \"near.h\"\nCOMMON"}};
    Sources sources = sources_of(files);
    const auto named = [](const auto& closure, std::string_view word) {
        return std::ranges::any_of(closure, [&](const auto& file) { return file->names(word); });
    };
    const auto beside = sources.closure("rt/", "#include \"near.h\"\n#include \"missing.h\"\n");
    CHECK(beside.size() == 2);
    CHECK(named(beside, "NEAR") && !named(beside, "FAR"));
    // common.h lies in the shader folder, and so does the near.h beside it.
    const auto above = sources.closure("rt/", "#include \"common.h\"\n");
    CHECK(above.size() == 3);
    CHECK(named(above, "FAR") && !named(above, "NEAR"));
}

TEST(shaders, only_what_a_shader_reads_tells_it_apart)
{
    const uint64_t plain = key(k_common, pixel());
    CHECK(key(k_common, pixel({{"USE_VIGNETTE", "1"}})) == plain, "a macro the files do not name");
    CHECK(key(k_common, pixel({{"USE_DOF", "1"}})) != plain, "a macro an included file names");
    CHECK(key(k_common, pixel({{"USE_DOF", "1"}})) != key(k_common, pixel({{"USE_DOF", "2"}})));

    const std::vector<Definition> defines{{"USE_DOF", "1"}, {"VALUE", "3"}}, turned{{"VALUE", "3"}, {"USE_DOF", "1"}};
    CHECK(key(k_common, pixel(defines)) == key(k_common, pixel(turned)), "the order of the macros");

    CHECK(key(k_common, pixel(), {.waveLanes = 32}) == plain, "the graphics card of a shader that does not ask for it");
    CHECK(key({{"common.h", "GRIZZLY_WAVE_LANES"}}, pixel(), {.waveLanes = 32}) !=
        key({{"common.h", "GRIZZLY_WAVE_LANES"}}, pixel(), {.waveLanes = 64}));
    CHECK(key({{"common.h", "GRIZZLY_WAVE_LANES"}}, pixel(), {.waveLanes = 32, .plainEngine = true}) ==
        key({{"common.h", "GRIZZLY_WAVE_LANES"}}, pixel()));
}

TEST(shaders, an_edit_of_an_included_file_makes_a_new_shader)
{
    Files files = k_common;
    Sources sources = sources_of(files);
    const PermutationKey before = KeyOf({}, sources, pixel());
    files["common.h"] += "// edited\n";
    CHECK(KeyOf({}, sources, pixel()).whole() == before.whole(), "the files are remembered");
    sources.forget();
    const PermutationKey after = KeyOf({}, sources, pixel());
    CHECK(after.source != before.source);
    CHECK(after.name == before.name, "the player's cache holds one file for both");
}

TEST(shaders, a_permutation_says_what_the_compiler_is_run_with)
{
    Sources sources = sources_of(k_common);
    using Command = std::vector<std::wstring>;
    const auto follows = [](const Command& command, const wchar_t* option, const wchar_t* value) {
        const auto place = std::find(command.begin(), command.end(), option);
        return place != command.end() && place + 1 != command.end() && *(place + 1) == value;
    };
    const auto count = [](const Command& command, const wchar_t* word) { return std::count(command.begin(), command.end(), word); };
    Permutation folder = pixel({{"USE_DOF", "1"}});
    folder.path = "dx11/test.ps";
    const Command engine = PermutationCommand({.waveLanes = 32}, sources, folder);
    CHECK(engine.front() == L"test.ps", "an engine shader is known by its leaf");
    CHECK(follows(engine, L"-E", L"main") && follows(engine, L"-T", L"ps_6_6") && follows(engine, L"-HV", L"2018"));
    CHECK(follows(engine, L"-D", L"USE_DOF=1"), "its own macros come first");
    CHECK(count(engine, L"GRIZZLY_WAVE_LANES=32") == 1 && count(engine, L"SMAP_ARRAY=1") == 0);

    folder.path = "rt/test.hlsl";
    folder.target = "cs_6_5";
    folder.native = true;
    const Command native = PermutationCommand({}, sources, folder);
    CHECK(native.front() == L"rt/test.hlsl");
    CHECK(follows(native, L"-T", L"cs_6_5") && follows(native, L"-HV", L"2021"));
    CHECK(count(native, L"GRIZZLY_SM=65") == 1 && count(native, L"SMAP_ARRAY=1") == 1);
}

TEST(shaders, the_entry_point_is_the_one_the_source_names)
{
    CHECK(std::string_view(EntryPoint('v', "void main_vs_2_0() {}")) == "main_vs_2_0");
    CHECK(std::string_view(EntryPoint('p', "void main_ps_1_1() {} void main_ps_2_0() {}")) == "main_ps_1_1");
    CHECK(std::string_view(EntryPoint('p', "void main_vs_2_0() {}")) == "main");
    CHECK(std::string_view(EntryPoint('c', "void main() {}")) == "main");
}

TEST(shaders, the_index_of_a_pack_comes_back_as_it_was_written)
{
    const std::vector<uint8_t> bytes = WritePackIndex({{30, 3}, {10, 1}, {20, 0}});
    PackIndex index;
    std::string error;
    CHECK(index.read(bytes.data(), bytes.size(), error), "%s", error.c_str());
    CHECK(index.size() == 3);
    CHECK(index.find(10) && index.find(10)->module == 1);
    CHECK(index.find(20) && index.find(20)->module == 0);
    CHECK(!index.find(15));
    CHECK(PackModule(0xAB) == "modules/00000000000000ab.gzv");

    for (size_t size = 0; size < bytes.size(); ++size)
        CHECK(!index.read(bytes.data(), size, error) && !index.size(), "cut off at %zu", size);
    std::vector<uint8_t> other = bytes;
    other[4] ^= 1;
    CHECK(!index.read(other.data(), other.size(), error), "another version");
    other = bytes;
    std::swap_ranges(other.begin() + 12, other.begin() + 28, other.begin() + 28);
    CHECK(!index.read(other.data(), other.size(), error), "the entries out of order");
}

TEST(shaders, the_list_of_options_is_sound)
{
    const std::string fault = OptionsFault();
    CHECK(fault.empty(), "%s", fault.c_str());
}

TEST(shaders, a_release_brings_the_presets_and_each_with_one_setting_changed)
{
    const Files files{{"common.h", "USE_DOF SUN_QUALITY SMAP_ARRAY"}};
    Sources sources = sources_of(files);
    const auto declared = [&](const char* path, std::string_view source, bool native = false) {
        return DeclaredPermutations(sources, path, source, native);
    };
    CHECK(declared("plain.ps", "float4 main() {}").size() == 1);
    CHECK(declared("plain_msaa.ps", "float4 main() {}").empty(), "a file of no pass");

    // Every preset has the depth of field, which is changed alone: five qualities with it and five without.
    const auto two = declared("two.ps", "#include \"common.h\"\n");
    CHECK(two.size() == 10, "%zu", two.size());
    CHECK(std::ranges::all_of(two, [](const auto& p) { return defined(p, "SMAP_ARRAY", "1"); }), "the constants");
    CHECK(std::ranges::count_if(two, [](const auto& p) { return defined(p, "SUN_QUALITY", "4"); }) == 2);

    CHECK(declared("any.vs", "SKIN_0").size() == 2);
    CHECK(declared("deffer_x.ps", "USE_LM_HEMI TESS_HM").size() == 8);
    CHECK(declared("other_x.ps", "USE_LM_HEMI TESS_HM").size() == 1, "what a pass adds goes to its own files");
    CHECK(declared("any.ps", "USE_FILMGRAIN").size() == 1, "a switch of the console is not packed");

    const auto cards = declared("any.cs", "GRIZZLY_WAVE_LANES");
    CHECK(cards.size() == 5);
    CHECK(std::ranges::any_of(cards, [](const auto& p) { return p.waveLanes == 64; }));

    const auto native = declared("rt/any.hlsl", "RT_AO_HALF USE_DOF", true);
    CHECK(native.size() == 2);
    CHECK(defined(native[0], "RT_AO_HALF", "1") && !defined(native[0], "SMAP_ARRAY", "1"));
}

TEST(shaders, what_the_renderer_asks_for_is_what_the_list_declares)
{
    std::vector<Definition> defines;
    AddOption(defines, Option::Reflections, 0);
    CHECK(defines.empty());
    AddOption(defines, Option::Reflections, 3);
    CHECK(defines == (std::vector<Definition>{{"USE_REFLECTIONS", "1"}, {"SSR_QUALITY", "3"}}));
    defines.clear();
    AddOption(defines, Option::Technicolor, 7);
    CHECK(defines == (std::vector<Definition>{{"USE_TECHICOLOR", "1"}}), "past the end of the list its last value");
    defines.clear();
    AddNumber(defines, Option::ShadowMap, 3000);
    CHECK(defines == (std::vector<Definition>{{"SMAP_size", "3000"}}));
}

TEST(shaders, one_key_is_one_module)
{
    std::string reason;
    if (!LoadCompiler(nullptr, reason))
        return tests::skip(reason.c_str());

    Sources sources = sources_of(k_common);
    const auto compile = [&](const Permutation& permutation) {
        std::vector<uint8_t> container;
        std::string messages;
        CHECK(CompilePermutation({}, sources, permutation, container, messages), "%s", messages.c_str());
        CHECK(IsContainer(container.data(), container.size()));
        return container;
    };
    const std::vector<uint8_t> plain = compile(pixel());
    CHECK(compile(pixel({{"USE_VIGNETTE", "1"}})) == plain);
    CHECK(compile(pixel({{"USE_DOF", "1"}})) != plain);

    Permutation broken = pixel();
    broken.source = "float4 main() : SV_Target { return nothing; }";
    std::vector<uint8_t> container;
    std::string messages;
    CHECK(!CompilePermutation({}, sources, broken, container, messages));
    CHECK(container.empty() && messages.find("error:") != std::string::npos, "%s", messages.c_str());
}
