#include "stdafx.h"
#include "r2.h"
#include "Layers/Vulkan/Render/SceneOutput.h"
#include "Layers/Vulkan/Render/ShaderResourceTraits.h"
#include "xrCore/FileCRC32.h"
#include "da_dxc.h"
#include "xrEngine/da_watchdog.h"

#include "gvk_shader.h"

#include <optional>

namespace xray::render
{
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
    pcstr extension = ".hlsl";
    switch (pTarget[0])
    {
    case 'p':
        extension = ".ps";
        _result = create_shader(buffer, buffer_size, reflection, file_name, (SPS*&)result);
        break;
    case 'v':
    {
        extension = ".vs";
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
        extension = ".gs";
        _result = create_shader(buffer, buffer_size, reflection, file_name, (SGS*&)result);
        break;
    case 'c':
        extension = ".cs";
        _result = create_shader(buffer, buffer_size, reflection, file_name, (SCS*&)result);
        break;
    case 'h':
        extension = ".hs";
        _result = create_shader(buffer, buffer_size, reflection, file_name, (SHS*&)result);
        break;
    case 'd':
        extension = ".ds";
        _result = create_shader(buffer, buffer_size, reflection, file_name, (SDS*&)result);
        break;
    default:
        NODEFAULT;
    }

    // The module as it is (spirv-dis or RenderDoc read it).
    if (disasm)
    {
        string_path dname;
        strconcat(sizeof(dname), dname, "disasm" DELIMITER, file_name, extension, ".spv");
        if (IWriter* W = FS.w_open("$app_data_root$", dname))
        {
            W->w(view.spirv, view.spirvWords * sizeof(u32));
            FS.w_close(W);
        }
    }

    return _result;
}

class shader_name_holder
{
    size_t pos{};
    string_path name;

public:
    void append(cpcstr string)
    {
        // string_path is finite and the option list is not - clamp instead of writing past it.
        const size_t size = xr_strlen(string);
        for (size_t i = 0; i < size && pos < sizeof(name) - 1; ++i)
        {
            name[pos] = string[i];
            ++pos;
        }
    }

    void append(u32 value)
    {
        if (pos < sizeof(name) - 1)
        {
            name[pos] = '0' + char(value); // NOLINT
            ++pos;
        }
    }

    void finish()
    {
        name[pos] = '\0';
    }

    pcstr c_str() const { return name; }
};

class shader_options_holder
{
    size_t pos{};
    gvk::ShaderMacro m_options[128];

public:
    void add(const xr_vector<gvk::ShaderMacro>& macros)
    {
        for (auto macro : macros)
        {
            m_options[pos] = std::move(macro);
            ++pos;
        }
    }

    void add(cpcstr name, cpcstr value)
    {
        m_options[pos] = { name, value };
        ++pos;
    }

    void finish()
    {
        m_options[pos] = { nullptr, nullptr };
    }

    gvk::ShaderMacro* data() { return m_options; }
};


// The release's own copy of the cache (gamedata\shaders_cache_pack in the mod's archive, a QA sweep of the presets on
// every renderer, tools\package\build_shader_pack.ps1): read where the player's has no valid file. Every file
// carries its source's CRC with the includes, so one a shader edit outdated compiles as before. Empty with
// -no_shader_pack (da_dxc_pack_dir): the sweep that builds the pack compiles everything (the QA rig shares the live
// install's archive).
static void shader_pack_path(string_path& out, pcstr relative)
{
    out[0] = 0;
    if (!da_dxc_pack_dir()[0])
        return;
    string_path file;
    strconcat(sizeof(file), file, "shaders_cache_pack" DELIMITER, da_dxc_pack_dir(), relative);
    FS.update_path(out, "$game_data$", file);
}

constexpr char k_native_cache_root[] = "r6_spirv";
// An engine shader through DXC with its cache (container v2 under r6_v2) and the release's pack.
static HRESULT compile_dxc(pcstr name, pcstr extension, pcstr sh_name, IReader* fs, u32 fileCrc, pcstr entry,
    pcstr target, const gvk::ShaderMacro* options, bool disasm, void*& result)
{
    // The name the layer reports refused pipelines by, the cache file and its copy in the release's pack.
    string_path shader_name, cache_file, pack_file;
    {
        strconcat(sizeof(shader_name), shader_name, k_native_cache_root, DELIMITER, name, ".", extension, DELIMITER,
            sh_name);
        string_path relative, file;
        strconcat(sizeof(relative), relative, name, ".", extension, DELIMITER, sh_name);
        strconcat(sizeof(file), file, "shaders_cache_grizzly" DELIMITER, da_dxc_cache_dir(), relative);
        FS.update_path(cache_file, "$app_data_root$", file);
        shader_pack_path(pack_file, relative);
    }

    // Refused this session (DXC or the layer): no cache probe, no recompile.
    if (da_dxc_refused(cache_file, fileCrc))
        return E_FAIL;

    xr_vector<u8> object;
    if (da_dxc_cache_load(cache_file, fileCrc, object) ||
        (pack_file[0] && da_dxc_cache_load(pack_file, fileCrc, object)))
    {
        const HRESULT hr = create_shader(target, reinterpret_cast<const DWORD*>(object.data()), object.size(),
            shader_name, result, disasm);
        if (SUCCEEDED(hr))
            return hr;
    }

    string_path source_name;
    strconcat(sizeof(source_name), source_name, name, ".", extension);
    xr_string error;
    if (!da_dxc_compile_engine(source_name, fs->pointer(), fs->length(), options, entry, target, object, error))
    {
        da_dxc_note_refusal(cache_file, fileCrc);
        Msg("! [dxc] %s: %s", shader_name, error.c_str());
        for (const gvk::ShaderMacro* m = options; m && m->Name; ++m)
            Msg("!   with define: %s=%s", m->Name, m->Definition ? m->Definition : "");
        return E_FAIL;
    }
    // Only an object the layer accepted is cached; a rejected one is refused like a compile error.
    const HRESULT hr = create_shader(target, reinterpret_cast<const DWORD*>(object.data()), object.size(),
        shader_name, result, disasm);
    if (FAILED(hr))
    {
        da_dxc_note_refusal(cache_file, fileCrc);
        return hr;
    }
    da_dxc_cache_store(cache_file, fileCrc, object);
    return hr;
}

bool CRender::shader_compile(pcstr name, IReader* fs, pcstr pFunctionName,
    pcstr pTarget, u32 Flags, void*& result)
{
    // A cold cache compiles for a long while on the main thread (a renderer restart, the first start): it is alive.
    da_watchdog_beat();
    shader_options_holder options;
    shader_name_holder sh_name;

    // Don't move these variables to lower scope!
    string32 c_smap;
    string32 c_gloss;
    string32 c_sun_shafts;
    string32 c_sun_quality;

    // options:
    const auto appendShaderOption = [&](u32 option, cpcstr macro, cpcstr value)
    {
        if (option)
            options.add(macro, value);

        sh_name.append(option);
    };

    // External defines
    options.add(m_ShaderOptions);
    // The external option set must reach the cache KEY too, or adding a define serves stale
    // bytecode compiled without it. crc32 of name=value pairs, hex-appended (the built-in
    // appendShaderOption path already contributes digits; this covers everything else).
    {
        u32 opt_crc = 0;
        for (const auto& macro : m_ShaderOptions)
        {
            if (!macro.Name)
                break;
            opt_crc = crc32(macro.Name, u32(xr_strlen(macro.Name)), opt_crc);
            if (macro.Definition)
                opt_crc = crc32(macro.Definition, u32(xr_strlen(macro.Definition)), opt_crc);
        }
        if (opt_crc)
        {
            string32 opt_hex;
            xr_sprintf(opt_hex, "%08x", opt_crc);
            sh_name.append(static_cast<cpcstr>(opt_hex));
        }
    }

    // Shadow map size
    {
        xr_sprintf(c_smap, "%u", m_SMAPSize);
        options.add("SMAP_size", c_smap);
        sh_name.append(c_smap);
    }

    // What every renderer of this engine has: the macros stay for the shaders of mods that ask for them. The sun's
    // cascades are one array view of s_smap (shadow.h), the normal and the material word lie in the position target
    // (gbuffer_pack.h), the ambient occlusion is a pass of its own that combine_1 samples. The original's combine_1.ps, which
    // does not, computes its own in ssao.ps, and that file does nothing without a quality.
    for (pcstr macro : {"FP16_FILTER", "FP16_BLEND", "USE_HWSMAP", "USE_HWSMAP_PCF", "USE_BRANCHING", "USE_VTF", "SM_5",
             "SAD4_SUPPORTED", "SMAP_ARRAY", "GBUFFER_OPTIMIZATION", "USE_GTAO"})
        options.add(macro, "1");
    options.add("SSAO_QUALITY", "3");

    // Static sun on R2 and higher
    appendShaderOption(o.sunstatic, "USE_R2_STATIC_SUN", "1");

    // Force gloss
    {
        xr_sprintf(c_gloss, "%f", o.forcegloss_v);
        appendShaderOption(o.forcegloss, "FORCE_GLOSS", c_gloss);
    }

    // skinning
    // SKIN_NONE
    appendShaderOption(!m_skinning, "SKIN_NONE", "1");

    // SKIN_0
    appendShaderOption(m_skinning, "SKIN_0", "1");

    //	Igor: need restart options
    // Soft water
    {
        const bool softWater = RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_SOFT_WATER);
        appendShaderOption(softWater, "USE_SOFT_WATER", "1");
    }

    // Soft particles
    {
        const bool useSoftParticles = RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_SOFT_PARTICLES);
        appendShaderOption(useSoftParticles, "USE_SOFT_PARTICLES", "1");
    }

    // Depth of field
    {
        const bool dof = RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_DOF);
        appendShaderOption(dof, "USE_DOF", "1");
    }

    appendShaderOption(ps_r2_technicolor, "USE_TECHICOLOR", "1");
    appendShaderOption(ps_r2_vignette, "USE_VIGNETTE", "1");
    appendShaderOption(ps_r2_filmgrain, "USE_FILMGRAIN", "1");
    // The visor's dirt is a mask's and is switched per frame by whether a mask is up, so it is
    // always compiled: a define would cost a shader restart every time a mask goes on or off.
    appendShaderOption(RImplementation.o.advancedpp, "USE_LENS_DIRT", "1");
    appendShaderOption(ps_r2_lenswater, "USE_LENS_WATER", "1");
    // Water screen-space reflections. USE_REFLECTIONS gates the whole SSLR branch in the
    // water shader (it was once never defined - "sky reflects but nothing else").
    // Driven by the existing r3_water_refl token: off drops the define entirely and the water
    // falls back to the plain cubemap at zero cost; SSR_QUALITY picks the march length in
    // ogse_reflections.h, and its value lands in the shader-cache name via sh_name.append.
    {
        appendShaderOption(ps_r_water_reflection ? 1 : 0, "USE_REFLECTIONS", "1");
        static string16 c_water_reflection;
        xr_sprintf(c_water_reflection, "%u", ps_r_water_reflection);
        appendShaderOption(ps_r_water_reflection, "SSR_QUALITY", c_water_reflection);
        // Dithers each pixel's ray start so the fixed-stride march breaks its stair-step
        // banding into fine noise instead of visible terraces along reflection edges.
        appendShaderOption(
            ps_r_water_reflection && ps_r2_ls_flags_ext.test(R3FLAGEXT_SSR_JITTER), "SSR_JITTER", "1");
    }
    appendShaderOption(RImplementation.o.advancedpp && ps_r2_sss_enable, "USE_SSHAFTS", "1");
    // No USE_FXAA: no shader reads it, and anti-aliasing switches live now (r__aa).

    // Sun shafts
    if (RImplementation.o.advancedpp && ps_r_sun_shafts)
    {
        xr_sprintf(c_sun_shafts, "%d", ps_r_sun_shafts);
        options.add("SUN_SHAFTS_QUALITY", c_sun_shafts);
        sh_name.append(ps_r_sun_shafts);
    }
    else
        sh_name.append(static_cast<u32>(0));

    // Sun quality
    if (RImplementation.o.advancedpp && ps_r_sun_quality)
    {
        xr_sprintf(c_sun_quality, "%d", ps_r_sun_quality);
        options.add("SUN_QUALITY", c_sun_quality);
        sh_name.append(ps_r_sun_quality);
    }
    else
        sh_name.append(static_cast<u32>(0));

    // Steep parallax
    {
        const bool steepParallax = RImplementation.o.advancedpp && ps_r2_ls_flags.test(R2FLAG_STEEP_PARALLAX);
        appendShaderOption(steepParallax, "ALLOW_STEEPPARALLAX", "1");
    }

    // finish
    options.finish();
    sh_name.finish();

    char extension[3];
    strncpy_s(extension, pTarget, 2);

    string_path filename;
    strconcat(sizeof(filename), filename, "r6" DELIMITER, name, ".", extension);

    string_path file_name, pack_name;
    {
        string_path file;
        strconcat(sizeof(file), file, "shaders_cache_grizzly" DELIMITER, filename, DELIMITER, sh_name.c_str());
        strconcat(sizeof(filename), filename, filename, DELIMITER, sh_name.c_str());
        FS.update_path(file_name, "$app_data_root$", file);
        shader_pack_path(pack_name, filename);
    }

    string_path shadersFolder;
    FS.update_path(shadersFolder, "$game_shaders$", RImplementation.getShaderPath());

    // A shader that writes a display's colour is compiled, and known by its hash, with the way into the linear scene.
    xr_string wrapped;
    std::optional<IReader> converted;
    if (pTarget[0] == 'p' &&
        scene_output::wrap({static_cast<pcstr>(fs->pointer()), size_t(fs->length())}, wrapped))
    {
        fs = &converted.emplace(wrapped.data(), wrapped.size());
    }

    u32 fileCrc = 0;
    getFileCrc32(fs, shadersFolder, fileCrc);
    fs->seek(0);

    // Every shader is compiled by DXC to SPIR-V; there is no other compiler to fall back to.
    if (!da_dxc_active())
    {
        Msg("! %s: the Vulkan renderer compiles shaders only through DXC, which is not available", filename);
        return false;
    }
    return SUCCEEDED(compile_dxc(name, extension, sh_name.c_str(), fs, fileCrc, pFunctionName, pTarget, options.data(),
        o.disasm, result));
}
} // namespace xray::render
