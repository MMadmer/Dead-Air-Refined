#include "stdafx.h"
#include "Layers/Vulkan/Render/Renderer.h"
#include "Layers/Vulkan/Render/ShaderResourceTraits.h"
#include "Layers/Vulkan/Backend/da_dxc.h"
#include "xrEngine/da_watchdog.h"

#include "gvk_shader_display.h"
#include "gvk_shader_options.h"

namespace xray::render
{
namespace gs = gvk::shader;

void CRender::addShaderOption(const char* name, const char* value)
{
    gvk::ShaderMacro macro = {name, value};
    m_ShaderOptions.push_back(macro);
}

template <typename T>
static bool create_shader(u32 const* buffer, size_t const buffer_size, const gvk::shader::Reflection& reflection,
    LPCSTR const file_name, T*& result)
{
    if (const gvk::Result made = ShaderTypeTraits<T>::CreateHWShader(buffer, buffer_size, result->sh); gvk::Failed(made))
    {
        Msg("! the shader %s was refused: %s", file_name, gvk::Text(made));
        return false;
    }

    // The Vulkan layer names refused pipelines by these.
    if (result->sh)
    {
        result->sh->SetDebugName(file_name);
    }

    // Parse constant table data
    result->constants.parse(reflection, ShaderTypeTraits<T>::GetShaderDest());
    return true;
}

// `buffer` is a container v2 (SPIR-V with its reflection).
static bool create_shader(LPCSTR const pTarget, u32 const* buffer, size_t const buffer_size,
    LPCSTR const file_name, void*& result, bool const disasm)
{
    gvk::shader::ContainerView view;
    std::string error;
    if (!gvk::shader::ReadContainer(buffer, buffer_size, view, error))
    {
        Msg("! %s: the shader container does not read: %s", file_name, error.c_str());
        return false;
    }
    // Its constant table holds what the code reads.
    gvk::shader::MarkReadMembers(view.spirv, view.spirvWords, view.reflection);
    const gvk::shader::Reflection& reflection = view.reflection;

    bool created{};
    switch (pTarget[0])
    {
    case 'p':
        created = create_shader(buffer, buffer_size, reflection, file_name, (SPS*&)result);
        break;
    case 'v':
    {
        SVS* svs_result = (SVS*)result;
        created = create_shader(buffer, buffer_size, reflection, file_name, svs_result);
        if (created)
        {
            // The input signature is the container itself: its reflection names the inputs the shader reads.
            svs_result->signature = RImplementation.Resources->_CreateInputSignature(buffer, buffer_size);

            // Classify the inputs once per signature: only POSITION and system values means
            // the position-only fast geometry may stand in for the full vertex format.
            if (svs_result->signature)
            {
                bool position_only = true;
                for (const gvk::shader::Signature& input : reflection.inputs)
                {
                    if (input.systemValue != gvk::shader::SystemValue::None || input.location == ~0u)
                        continue;
                    if (input.semantic != "POSITION")
                    {
                        position_only = false;
                        break;
                    }
                }
                svs_result->signature->position_only = position_only;
            }
        }
        break;
    }
    case 'g':
        created = create_shader(buffer, buffer_size, reflection, file_name, (SGS*&)result);
        break;
    case 'c':
        created = create_shader(buffer, buffer_size, reflection, file_name, (SCS*&)result);
        break;
    case 'h':
        created = create_shader(buffer, buffer_size, reflection, file_name, (SHS*&)result);
        break;
    case 'd':
        created = create_shader(buffer, buffer_size, reflection, file_name, (SDS*&)result);
        break;
    default:
        Msg("! %s: there are no shaders of target [%s]", file_name, pTarget);
        return false;
    }

    // The module as it is (spirv-dis or RenderDoc read it).
    if (disasm)
    {
        string_path dname;
        strconcat(sizeof(dname), dname, "disasm" DELIMITER, file_name, ".spv");
        if (IWriter* W = FS.w_open("$app_data_root$", dname))
        {
            W->w(view.spirv, view.spirvWords * sizeof(u32));
            FS.w_close(W);
        }
    }

    return created;
}

// An engine shader from the player's cache or the release's pack, else through DXC.
static bool make_shader(const gs::Permutation& permutation, bool disasm, void*& result, gs::Closure& files)
{
    const gs::PermutationKey key = da_dxc_key(permutation, &files);
    // Refused by DXC, by the layer or by the release's pack: no cache probe, no compile.
    if (da_dxc_refused(permutation, key))
        return false;

    // The layer reports refused pipelines by this name.
    const xr_string name = da_dxc_name(permutation, key);
    const auto create = [&](const xr_vector<u8>& object) {
        return create_shader(permutation.target.c_str(), reinterpret_cast<const u32*>(object.data()), object.size(),
            name.c_str(), result, disasm);
    };

    xr_vector<u8> object;
    if (da_dxc_load(permutation, key, object) && create(object))
        return true;

    xr_string error;
    if (!da_dxc_compile_engine(permutation, object, error))
    {
        da_dxc_note_refusal(key);
        Msg("! [dxc] %s: %s", name.c_str(), error.c_str());
        for (const gs::Definition& define : permutation.defines)
            Msg("!   with define: %s=%s", define.name.c_str(), define.value.c_str());
        return false;
    }
    // Only an object the layer accepted is cached; a rejected one is refused like a compile error.
    const bool created = create(object);
    if (created)
        da_dxc_store(permutation, key, object);
    else
        da_dxc_note_refusal(key);
    return created;
}

// The macros and the values that a release brings compiled are gvk_shader_options.inl's.
struct CRender::TakenOption
{
    gs::Option option;
    pcstr setting; // the command of the console that says it; none where no setting does
    bool of_post; // what the advanced post-process draws
    u32 (*value)(const CRender& render);
};

std::span<const CRender::TakenOption> CRender::taken_options()
{
    using enum gs::Option;
    static constexpr TakenOption options[] = {
        {ShadowMap, "r2_smap_size", false, [](const CRender& r) -> u32 { return r.m_SMAPSize; }},
        {StaticSun, nullptr, false, [](const CRender& r) -> u32 { return r.o.sunstatic; }},
        {SoftWater, "r2_soft_water", true, [](const CRender&) -> u32 { return ps_r2_ls_flags.test(R2FLAG_SOFT_WATER); }},
        {SoftParticles, "r2_soft_particles", true,
            [](const CRender&) -> u32 { return ps_r2_ls_flags.test(R2FLAG_SOFT_PARTICLES); }},
        {DepthOfField, "r2_dof_enable", true, [](const CRender&) -> u32 { return ps_r2_ls_flags.test(R2FLAG_DOF); }},
        {LensDirt, nullptr, true, [](const CRender&) -> u32 { return 1; }},
        {ScreenShafts, "r2_sss_enable", true, [](const CRender&) -> u32 { return ps_r2_sss_enable; }},
        {SunShafts, "r2_sun_shafts", true, [](const CRender&) -> u32 { return ps_r_sun_shafts; }},
        {SunQuality, "r2_sun_quality", true, [](const CRender&) -> u32 { return ps_r_sun_quality; }},
        {SteepParallax, "r2_steep_parallax", true,
            [](const CRender&) -> u32 { return ps_r2_ls_flags.test(R2FLAG_STEEP_PARALLAX); }},
        {Technicolor, "r2_technicolor", false, [](const CRender&) -> u32 { return ps_r2_technicolor; }},
        {Vignette, "r2_vignette", false, [](const CRender&) -> u32 { return ps_r2_vignette; }},
        {FilmGrain, "r2_filmgrain", false, [](const CRender&) -> u32 { return ps_r2_filmgrain; }},
        {LensWater, "r2_lenswater", false, [](const CRender&) -> u32 { return ps_r2_lenswater; }},
        {Reflections, "r3_water_refl", false, [](const CRender&) -> u32 { return ps_r_water_reflection; }},
        {ReflectionJitter, "r3_water_refl_jitter", false,
            [](const CRender&) -> u32 { return ps_r_water_reflection && ps_r2_ls_flags_ext.test(R3FLAGEXT_SSR_JITTER); }},
    };
    return options;
}

xr_vector<CRender::ShaderOption> CRender::shader_options() const
{
    xr_vector<ShaderOption> options;
    for (const TakenOption& taken : taken_options())
    {
        if (!taken.of_post || o.advancedpp)
            options.push_back({taken.option, taken.value(*this)});
    }
    return options;
}

// A setting that starts to size or to choose a target belongs here; what the shaders are made from is named above.
xr_vector<pcstr> CRender::SettingsMadeFrom() const
{
    xr_vector<pcstr> names{
        // the swap chain
        "r__hdr_output", "r__framegen",
        // the render size
        "r__dlss", "r__dlss_model", "r__fsr", "r__xess",
        // the traced effects
        "r__rtao", "r__rt_gi", "r__rt_quality", "r__rt_reflections", "r__rt_shadows",
        // the other targets
        "r2_ssao_mode", "r3_dynamic_wet_surfaces_sm_res", "r__visor_drops", "r__water_ripple",
    };
    for (const TakenOption& taken : taken_options())
    {
        if (taken.setting)
            names.push_back(taken.setting);
    }
    return names;
}

u64 CRender::shader_settings() const
{
    // Which textures a model's shader takes and whether it is tessellated are settings too (Blender_Recorder.cpp,
    // TextureDescrManager.cpp, uber_deffer.cpp).
    const u32 taken[] = {ps_r2_ls_flags.test(R2FLAG_DETAIL_BUMP), u32(ps_r__parallax_force),
        ps_r2_ls_flags_ext.test(R2FLAGEXT_ENABLE_TESSELLATION)};
    u64 key = gs::Digest(taken, sizeof(taken));
    for (const ShaderOption& one : shader_options())
        key = gs::Digest(&one.value, sizeof(one.value), key);
    return key;
}

void CRender::forget_changed_shaders()
{
    xr_vector<ShaderOption> now = shader_options();
    u32 changed = 0;
    for (size_t i = 0; i < m_made_with.size(); ++i)
        changed |= u32(m_made_with[i] != now[i]) << i;
    if (changed)
        Resources->ForgetShadersOf(changed);
    m_made_with = std::move(now);
}

bool CRender::shader_compile(pcstr name, IReader* fs, pcstr pFunctionName,
    pcstr pTarget, u32 Flags, void*& result, u32& settings)
{
    // A cold cache compiles for a long while on the main thread (a renderer restart, the first start): it is alive.
    da_watchdog_beat();

    // Every shader is compiled by DXC to SPIR-V; there is no other compiler to fall back to.
    if (!da_dxc_active())
    {
        Msg("! %s: the Vulkan renderer compiles shaders only through DXC, which is not available", name);
        return false;
    }

    gs::Permutation permutation;
    // A pass writes the options it adds after the file's name: "deffer_base_bump(TESS_HM,)".
    permutation.path = gs::SourcePath(std::string(name, strcspn(name, "(")) + "." + std::string(pTarget, 2));
    permutation.source = {static_cast<pcstr>(fs->pointer()), size_t(fs->length())};
    // A shader that writes a display's colour is compiled, and known by its text, with the way into the linear scene.
    std::string wrapped;
    if (pTarget[0] == 'p')
    {
        const bool light = gs::StatesLight(permutation.source, da_dxc_sources());
        static_cast<SPS*>(result)->states_light = light;
        if (!light && gs::TakeIntoScene(permutation.source, da_dxc_sources(), wrapped))
            permutation.source = wrapped;
    }
    permutation.entry = pFunctionName;
    permutation.target = pTarget;

    std::vector<gs::Definition>& defines = permutation.defines;
    for (const gvk::ShaderMacro& macro : m_ShaderOptions)
        defines.push_back({macro.Name, macro.Definition ? macro.Definition : ""});
    gs::AddConstants(defines);
    gs::AddOption(defines, gs::Option::Skinning, m_skinning != 0);
    if (o.forcegloss)
        defines.push_back({"FORCE_GLOSS", std::to_string(o.forcegloss_v)});
    const xr_vector<ShaderOption> options = shader_options();
    for (const auto [option, value] : options)
        option == gs::Option::ShadowMap ? gs::AddNumber(defines, option, value) : gs::AddOption(defines, option, value);

    gs::Closure files;
    const bool made = make_shader(permutation, o.disasm, result, files);
    settings = 0;
    for (size_t i = 0; i < options.size(); ++i)
        settings |= u32(gs::ReadsOption(files, options[i].option)) << i;
    return made;
}
} // namespace xray::render
