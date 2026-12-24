#include "stdafx.h"
#include "r2.h"
#include "Layers/Vulkan/Render/SceneOutput.h"
#include "Layers/Vulkan/Render/ShaderResourceTraits.h"
#include "da_dxc.h"
#include "xrEngine/da_watchdog.h"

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
static HRESULT create_shader(DWORD const* buffer, size_t const buffer_size, const gvk::shader::Reflection& reflection,
    LPCSTR const file_name, T*& result)
{
    HRESULT _hr = ShaderTypeTraits<T>::CreateHWShader(buffer, buffer_size, result->sh);
    if (!SUCCEEDED(_hr))
    {
        Log("! Shader: ", file_name);
        Msg("! CreateHWShader hr == 0x%08x", _hr);
        return E_FAIL;
    }

    // The Vulkan layer names refused pipelines by these.
    if (result->sh)
    {
        result->sh->SetDebugName(file_name);
    }

    // Parse constant table data
    result->constants.parse(reflection, ShaderTypeTraits<T>::GetShaderDest());
    return S_OK;
}

// `buffer` is a container v2 (SPIR-V with its reflection).
static HRESULT create_shader(LPCSTR const pTarget, DWORD const* buffer, size_t const buffer_size,
    LPCSTR const file_name, void*& result, bool const disasm)
{
    gvk::shader::ContainerView view;
    std::string error;
    if (!gvk::shader::ReadContainer(buffer, buffer_size, view, error))
    {
        Msg("! %s: the shader container does not read: %s", file_name, error.c_str());
        return E_FAIL;
    }
    // Its constant table holds what the code reads.
    gvk::shader::MarkReadMembers(view.spirv, view.spirvWords, view.reflection);
    const gvk::shader::Reflection& reflection = view.reflection;

    HRESULT _result = E_FAIL;
    switch (pTarget[0])
    {
    case 'p':
        _result = create_shader(buffer, buffer_size, reflection, file_name, (SPS*&)result);
        break;
    case 'v':
    {
        SVS* svs_result = (SVS*)result;
        _result = create_shader(buffer, buffer_size, reflection, file_name, svs_result);
        if (SUCCEEDED(_result))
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
        _result = create_shader(buffer, buffer_size, reflection, file_name, (SGS*&)result);
        break;
    case 'c':
        _result = create_shader(buffer, buffer_size, reflection, file_name, (SCS*&)result);
        break;
    case 'h':
        _result = create_shader(buffer, buffer_size, reflection, file_name, (SHS*&)result);
        break;
    case 'd':
        _result = create_shader(buffer, buffer_size, reflection, file_name, (SDS*&)result);
        break;
    default:
        Msg("! %s: there are no shaders of target [%s]", file_name, pTarget);
        return E_FAIL;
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

    return _result;
}

// An engine shader from the player's cache or the release's pack, else through DXC.
static HRESULT make_shader(const gs::Permutation& permutation, bool disasm, void*& result)
{
    const gs::PermutationKey key = da_dxc_key(permutation);
    // Refused this session (DXC or the layer): no cache probe, no recompile.
    if (da_dxc_refused(key))
        return E_FAIL;

    // The layer reports refused pipelines by this name.
    const xr_string name = da_dxc_name(permutation, key);
    const auto create = [&](const xr_vector<u8>& object) {
        return create_shader(permutation.target.c_str(), reinterpret_cast<const DWORD*>(object.data()), object.size(),
            name.c_str(), result, disasm);
    };

    xr_vector<u8> object;
    if (da_dxc_load(permutation, key, object))
    {
        const HRESULT hr = create(object);
        if (SUCCEEDED(hr))
            return hr;
    }

    xr_string error;
    if (!da_dxc_compile_engine(permutation, object, error))
    {
        da_dxc_note_refusal(key);
        Msg("! [dxc] %s: %s", name.c_str(), error.c_str());
        for (const gs::Definition& define : permutation.defines)
            Msg("!   with define: %s=%s", define.name.c_str(), define.value.c_str());
        return E_FAIL;
    }
    // Only an object the layer accepted is cached; a rejected one is refused like a compile error.
    const HRESULT hr = create(object);
    if (SUCCEEDED(hr))
        da_dxc_store(permutation, key, object);
    else
        da_dxc_note_refusal(key);
    return hr;
}

bool CRender::shader_compile(pcstr name, IReader* fs, pcstr pFunctionName,
    pcstr pTarget, u32 Flags, void*& result)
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
    xr_string wrapped;
    if (pTarget[0] == 'p' && scene_output::wrap(permutation.source, wrapped))
        permutation.source = wrapped;
    permutation.entry = pFunctionName;
    permutation.target = pTarget;

    // The macros and the values that a release brings compiled are gvk_shader_options.inl's.
    std::vector<gs::Definition>& defines = permutation.defines;
    const auto choose = [&defines](gs::Option option, u32 value) { gs::AddOption(defines, option, value); };
    for (const gvk::ShaderMacro& macro : m_ShaderOptions)
        defines.push_back({macro.Name, macro.Definition ? macro.Definition : ""});
    gs::AddConstants(defines);
    gs::AddNumber(defines, gs::Option::ShadowMap, m_SMAPSize);
    choose(gs::Option::StaticSun, o.sunstatic);
    if (o.forcegloss)
        defines.push_back({"FORCE_GLOSS", std::to_string(o.forcegloss_v)});
    choose(gs::Option::Skinning, m_skinning != 0);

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

    return SUCCEEDED(make_shader(permutation, o.disasm, result));
}
} // namespace xray::render
