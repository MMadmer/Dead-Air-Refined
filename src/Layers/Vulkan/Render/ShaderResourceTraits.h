#pragma once

#include "ResourceManager.h"

#include "gvk_shader_permutation.h"

namespace xray::render
{

template <typename T>
struct ShaderTypeTraits;

template <>
struct ShaderTypeTraits<SVS>
{
    using MapType = CResourceManager::map_VS;

    using LinkageType = gvk::ClassLinkage*;
    using HWShaderType = gvk::VertexShader*;
    using BufferType = u32 const*;
    using ResultType = gvk::Result;

    static inline const char* GetShaderExt() { return ".vs"; }

    static inline const char* GetCompilationTarget()
    {
        return "vs_5_0";
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* data)
    {
        target = GetCompilationTarget();
        entry = gvk::shader::EntryPoint('v', data);
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

        res = HW.pDevice->CreateVertexShader(buffer, size, linkage, &sh);
        UNUSED(name);

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_vertex; }
};

template <>
struct ShaderTypeTraits<SPS>
{
    using MapType = CResourceManager::map_PS;

    using LinkageType = gvk::ClassLinkage*;
    using HWShaderType = gvk::PixelShader*;
    using BufferType = u32 const*;
    using ResultType = gvk::Result;

    static inline const char* GetShaderExt() { return ".ps"; }

    static inline const char* GetCompilationTarget()
    {
        return "ps_5_0";
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* data)
    {
        target = GetCompilationTarget();
        entry = gvk::shader::EntryPoint('p', data);
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

        res = HW.pDevice->CreatePixelShader(buffer, size, linkage, &sh);
        UNUSED(name);

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_pixel; }
};

template <>
struct ShaderTypeTraits<SGS>
{
    using MapType = CResourceManager::map_GS;

    using LinkageType = gvk::ClassLinkage*;
    using HWShaderType = gvk::GeometryShader*;
    using BufferType = u32 const*;
    using ResultType = gvk::Result;

    static inline const char* GetShaderExt() { return ".gs"; }

    static inline const char* GetCompilationTarget()
    {
        return "gs_5_0";
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* /*data*/)
    {
        target = GetCompilationTarget();
        entry = "main";
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

        res = HW.pDevice->CreateGeometryShader(buffer, size, linkage, &sh);
        UNUSED(name);

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_geometry; }
};

template <>
struct ShaderTypeTraits<SHS>
{
    using MapType = CResourceManager::map_HS;

    using LinkageType = gvk::ClassLinkage*;
    using HWShaderType = gvk::HullShader*;
    using BufferType = u32 const*;
    using ResultType = gvk::Result;

    static inline const char* GetShaderExt() { return ".hs"; }

    static inline const char* GetCompilationTarget()
    {
        return "hs_5_0";
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* /*data*/)
    {
        target = GetCompilationTarget();
        entry = "main";
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

        res = HW.pDevice->CreateHullShader(buffer, size, linkage, &sh);
        UNUSED(name);

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_hull; }
};

template <>
struct ShaderTypeTraits<SDS>
{
    using MapType = CResourceManager::map_DS;

    using LinkageType = gvk::ClassLinkage*;
    using HWShaderType = gvk::DomainShader*;
    using BufferType = u32 const*;
    using ResultType = gvk::Result;

    static inline const char* GetShaderExt() { return ".ds"; }

    static inline const char* GetCompilationTarget()
    {
        return "ds_5_0";
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* /*data*/)
    {
        target = GetCompilationTarget();
        entry = "main";
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

        res = HW.pDevice->CreateDomainShader(buffer, size, linkage, &sh);
        UNUSED(name);

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_domain; }
};

template <>
struct ShaderTypeTraits<SCS>
{
    using MapType = CResourceManager::map_CS;

    using LinkageType = gvk::ClassLinkage*;
    using HWShaderType = gvk::ComputeShader*;
    using BufferType = u32 const*;
    using ResultType = gvk::Result;

    static inline const char* GetShaderExt() { return ".cs"; }

    static inline const char* GetCompilationTarget()
    {
        return "cs_5_0";
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* /*data*/)
    {
        target = GetCompilationTarget();
        entry = "main";
    }

    static inline ResultType CreateHWShader(BufferType buffer, size_t size, HWShaderType& sh,
        LinkageType linkage = nullptr, pcstr name = nullptr)
    {
        ResultType res{};

        res = HW.pDevice->CreateComputeShader(buffer, size, linkage, &sh);
        UNUSED(name);

        return res;
    }

    static inline u32 GetShaderDest() { return RC_dest_compute; }
};

template <>
inline CResourceManager::map_PS& CResourceManager::GetShaderMap()
{
    return m_ps;
}

template <>
inline CResourceManager::map_VS& CResourceManager::GetShaderMap()
{
    return m_vs;
}

template <>
inline CResourceManager::map_GS& CResourceManager::GetShaderMap()
{
    return m_gs;
}

template <>
inline CResourceManager::map_DS& CResourceManager::GetShaderMap()
{
    return m_ds;
}

template <>
inline CResourceManager::map_HS& CResourceManager::GetShaderMap()
{
    return m_hs;
}

template <>
inline CResourceManager::map_CS& CResourceManager::GetShaderMap()
{
    return m_cs;
}

template <typename T>
T* CResourceManager::CreateShader(cpcstr name, pcstr filename /*= nullptr*/, u32 flags /*= 0*/)
{
    typename ShaderTypeTraits<T>::MapType& sh_map = GetShaderMap<typename ShaderTypeTraits<T>::MapType>();
    pcstr key = name;
    auto iterator = sh_map.find(pstr(key));

    if (iterator != sh_map.end())
        return iterator->second;
    else
    {
        T* sh = xr_new<T>();

        sh->dwFlags |= xr_resource_flagged::RF_REGISTERED;
        sh_map.emplace(sh->set_name(key), sh);
        if (0 == xr_stricmp(name, "null"))
        {
            sh->sh = 0;
            return sh;
        }

        if (!filename)
            filename = name;
        sh->source = filename;

        // Remove ( and everything after it
        string_path shName;
        {
            pcstr pchr = strchr(filename, '(');
            const size_t size = std::min(pchr ? size_t(pchr - filename) : size_t(xr_strlen(filename)), sizeof(shName) - 1);
            memcpy(shName, filename, size);
            shName[size] = 0;
        }

        // Open file
        string_path cname;
        strconcat(cname, RImplementation.getShaderPath(), shName, ShaderTypeTraits<T>::GetShaderExt());
        FS.update_path(cname, "$game_shaders$", cname);

        // Try to open
        IReader* file = FS.r_open(cname);

        // Here we can fallback to "stub_default"
        bool fallback = m_shader_fallback_allowed;
        if (!file && fallback)
        {
        fallback:
            fallback = false;

            string_path tmp;
            strconcat(tmp, "stub_default", ShaderTypeTraits<T>::GetShaderExt());

            Msg("CreateShader: %s is missing or failed to compile. Replacing it with %s", cname, tmp);
            strconcat(cname, RImplementation.getShaderPath(), tmp);
            FS.update_path(cname, "$game_shaders$", cname);
            file = FS.r_open(cname);
        }
        // A clean exit, not an assert: xrDebug::Fail can be ignored or silenced, and the code
        // below would then read through the null. Reached only when the stub for this shader
        // stage is missing as well.
        if (!file)
        {
            Msg("! CreateShader: no source and no stub for [%s]", cname);
            CHECK_OR_EXIT(false, "Shader is missing and could not be replaced with a stub.\n\n"
                                 "Try to lower or reset the video settings.");
        }

        // Select target
        const xr_string source(static_cast<pcstr>(file->pointer()), file->length());
        pcstr c_target, c_entry;
        ShaderTypeTraits<T>::GetCompilationTarget(c_target, c_entry, source.c_str());
#ifdef NDEBUG
        flags |= gvk::COMPILE_PACK_MATRIX_ROW_MAJOR | gvk::COMPILE_OPTIMIZATION_LEVEL3;
#else
        flags |= gvk::COMPILE_PACK_MATRIX_ROW_MAJOR | gvk::COMPILE_DEBUG;
#endif

        // Compile
        const bool compiled = RImplementation.shader_compile(name, file, c_entry, c_target, flags, (void*&)sh, sh->settings);

        FS.r_close(file);

        VERIFY(compiled);

        if (!compiled && fallback)
            goto fallback;

        CHECK_OR_EXIT(compiled, "Your video card doesn't meet game requirements.\n\nTry to lower game settings.");

        return sh;
    }
}

// Whoever holds such a shader keeps it; the name is made again for the settings of then.
template <typename T>
void CResourceManager::ForgetShaders(u32 settings)
{
    typename ShaderTypeTraits<T>::MapType& sh_map = GetShaderMap<typename ShaderTypeTraits<T>::MapType>();
    for (auto it = sh_map.begin(); it != sh_map.end();)
    {
        T* const sh = it->second;
        if (sh->settings & settings)
        {
            it = sh_map.erase(it);
            sh->dwFlags &= ~xr_resource_flagged::RF_REGISTERED;
        }
        else
            ++it;
    }
}

template <typename T>
bool CResourceManager::DestroyShader(const T* sh)
{
    if (0 == (sh->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return false;

    typename ShaderTypeTraits<T>::MapType& sh_map = GetShaderMap<typename ShaderTypeTraits<T>::MapType>();

    pstr N = pstr(sh->cName.c_str());
    auto iterator = sh_map.find(N);

    if (iterator != sh_map.end())
    {
        sh_map.erase(iterator);
        return true;
    }

    Msg("! ERROR: Failed to find compiled shader '%s'", sh->cName.c_str());
    return false;
}
} // namespace xray::render
