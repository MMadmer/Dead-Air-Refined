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
xr_vector<CRender::ShaderOption> CRender::shader_options() const
{
    xr_vector<ShaderOption> options;
    const auto choose = [&options](gs::Option option, u32 value) { options.push_back({option, value}); };
    choose(gs::Option::ShadowMap, m_SMAPSize);
    choose(gs::Option::StaticSun, o.sunstatic);
    // What the advanced post-process draws.
    if (o.advancedpp)
    {
        choose(gs::Option::SoftWater, ps_r2_ls_flags.test(R2FLAG_SOFT_WATER));
        choose(gs::Option::SoftParticles, ps_r2_ls_flags.test(R2FLAG_SOFT_PARTICLES));
        choose(gs::Option::DepthOfField, ps_r2_ls_flags.test(R2FLAG_DOF));
        choose(gs::Option::LensDirt, 1);
        choose(gs::Option::ScreenShafts, ps_r2_sss_enable);
        choose(gs::Option::SunShafts, ps_r_sun_shafts);
        choose(gs::Option::SunQuality, ps_r_sun_quality);
        choose(gs::Option::SteepParallax, ps_r2_ls_flags.test(R2FLAG_STEEP_PARALLAX));
    }
    choose(gs::Option::Technicolor, ps_r2_technicolor);
    choose(gs::Option::Vignette, ps_r2_vignette);
    choose(gs::Option::FilmGrain, ps_r2_filmgrain);
    choose(gs::Option::LensWater, ps_r2_lenswater);
    choose(gs::Option::Reflections, ps_r_water_reflection);
    choose(gs::Option::ReflectionJitter, ps_r_water_reflection && ps_r2_ls_flags_ext.test(R3FLAGEXT_SSR_JITTER));
    return options;
}

u64 CRender::shader_settings() const
{
    // Which of a model's textures its shader takes is a setting too (Blender_Recorder.cpp, TextureDescrManager.cpp).
    const u32 taken[] = {ps_r2_ls_flags.test(R2FLAG_DETAIL_BUMP), u32(ps_r__parallax_force)};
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
