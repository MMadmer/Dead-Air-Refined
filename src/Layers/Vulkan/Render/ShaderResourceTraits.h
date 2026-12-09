#pragma once

#include "ResourceManager.h"

namespace xray::render::RENDER_NAMESPACE
{

template <typename T>
struct ShaderTypeTraits;

template <>
struct ShaderTypeTraits<SVS>
{
    using MapType = CResourceManager::map_VS;

    using LinkageType = gvk::ClassLinkage*;
    using HWShaderType = gvk::VertexShader*;
    using BufferType = DWORD const*;
    using ResultType = HRESULT;

    static inline const char* GetShaderExt() { return ".vs"; }

    static inline const char* GetCompilationTarget()
    {
        return HW.Caps.geometry_profile;
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* data)
    {
        entry = "main";

        if (strstr(data, "main_vs_1_1"))
        {
            target = "vs_1_1";
            entry = "main_vs_1_1";
        }
        else if (strstr(data, "main_vs_2_0"))
        {
            target = "vs_2_0";
            entry = "main_vs_2_0";
        }
        {
            target = GetCompilationTarget();
        }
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
    using BufferType = DWORD const*;
    using ResultType = HRESULT;

    static inline const char* GetShaderExt() { return ".ps"; }

    static inline const char* GetCompilationTarget()
    {
        return HW.Caps.raster_profile;
    }

    static void GetCompilationTarget(const char*& target, const char*& entry, const char* data)
    {
        entry = "main";
        if (strstr(data, "main_ps_1_1"))
        {
            target = "ps_1_1";
            entry = "main_ps_1_1";
        }
        else if (strstr(data, "main_ps_1_2"))
        {
            target = "ps_1_2";
            entry = "main_ps_1_2";
        }
        else if (strstr(data, "main_ps_1_3"))
        {
            target = "ps_1_3";
            entry = "main_ps_1_3";
        }
        else if (strstr(data, "main_ps_1_4"))
        {
            target = "ps_1_4";
            entry = "main_ps_1_4";
        }
        else if (strstr(data, "main_ps_2_0"))
        {
            target = "ps_2_0";
            entry = "main_ps_2_0";
        }
        {
            target = GetCompilationTarget();
        }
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
    using BufferType = DWORD const*;
    using ResultType = HRESULT;

    static inline const char* GetShaderExt() { return ".gs"; }

    static inline const char* GetCompilationTarget()
    {
        switch (HW.FeatureLevel)
        {
        case gvk::FEATURE_LEVEL_10_0:
            return "gs_4_0";
        case gvk::FEATURE_LEVEL_10_1:
            return "gs_4_1";
        case gvk::FEATURE_LEVEL_11_0:
        case gvk::FEATURE_LEVEL_11_1:
#       ifdef HAS_DX11_3
        case gvk::FEATURE_LEVEL_12_0:
        case gvk::FEATURE_LEVEL_12_1:
#       endif
            return "gs_5_0";
        }
        NODEFAULT;
        return "gs_4_0";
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
    using BufferType = DWORD const*;
    using ResultType = HRESULT;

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
    using BufferType = DWORD const*;
    using ResultType = HRESULT;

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
    using BufferType = DWORD const*;
    using ResultType = HRESULT;

    static inline const char* GetShaderExt() { return ".cs"; }

    static inline const char* GetCompilationTarget()
    {
        switch (HW.FeatureLevel)
        {
        case gvk::FEATURE_LEVEL_10_0:
            return "cs_4_0";
        case gvk::FEATURE_LEVEL_10_1:
            return "cs_4_1";
        case gvk::FEATURE_LEVEL_11_0:
        case gvk::FEATURE_LEVEL_11_1:
#       ifdef HAS_DX11_3
        case gvk::FEATURE_LEVEL_12_0:
        case gvk::FEATURE_LEVEL_12_1:
#       endif
            return "cs_5_0";
        }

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
    // A DXBC twin (dxc.md 3.6) lives next to the DXIL shader of the same name.
    string_path fxc_key;
    if (flags & RSC_FXC)
        key = strconcat(sizeof(fxc_key), fxc_key, name, "|fxc");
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
            CopyMemory(shName, filename, size);
            shName[size] = 0;
        }

        // Mesh and amplification shaders (R5 in DXC mode, mesh.md 3.6): "name#ms" in the vertex slot
        // and "name#as" in the geometry slot are name.ms / name.as. They have no stand-in: a failure
        // leaves sh null for the caller to see.
        pcstr extension = ShaderTypeTraits<T>::GetShaderExt();
        pcstr mesh_target = nullptr;
        if (const size_t length = xr_strlen(shName); length > 3 && shName[length - 3] == '#')
        {
            const u32 dest = ShaderTypeTraits<T>::GetShaderDest();
            if (dest == RC_dest_vertex && !xr_stricmp(shName + length - 3, "#ms"))
            {
                extension = ".ms";
                mesh_target = "ms_6_5";
            }
            else if (dest == RC_dest_geometry && !xr_stricmp(shName + length - 3, "#as"))
            {
                extension = ".as";
                mesh_target = "as_6_5";
            }
            if (mesh_target)
                shName[length - 3] = 0;
        }

        // Open file
        string_path cname;
        strconcat(cname, RImplementation.getShaderPath(), shName, extension);
        FS.update_path(cname, "$game_shaders$", cname);

        // Try to open
        IReader* file = FS.r_open(cname);
        if (!file && mesh_target)
        {
            Msg("! CreateShader: %s is missing", cname);
            return sh;
        }

        // Here we can fallback to "stub_default"
        bool fallback = m_shader_fallback_allowed && !mesh_target;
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

        // Duplicate and zero-terminate
        const auto size = file->length();
        char* const data = (pstr)xr_alloca(size + 1);
        CopyMemory(data, file->pointer(), size);
        data[size] = 0;

        // Select target
        pcstr c_target, c_entry;
        ShaderTypeTraits<T>::GetCompilationTarget(c_target, c_entry, data);
        if (mesh_target)
        {
            c_target = mesh_target;
            c_entry = "main";
        }
#if defined(USE_D3DX)
#   ifdef NDEBUG
        flags |= D3DXSHADER_PACKMATRIX_ROWMAJOR;
#   else
        flags |= D3DXSHADER_PACKMATRIX_ROWMAJOR | (xrDebug::DebuggerIsPresent() ? D3DXSHADER_DEBUG : 0);
#   endif
#else
#   ifdef NDEBUG
        flags |= gvk::COMPILE_PACK_MATRIX_ROW_MAJOR | gvk::COMPILE_OPTIMIZATION_LEVEL3;
#   else
        flags |= gvk::COMPILE_PACK_MATRIX_ROW_MAJOR | gvk::COMPILE_DEBUG;
#   endif
#endif

        // Compile
        HRESULT const _hr = RImplementation.shader_compile(name, file, c_entry, c_target, flags, (void*&)sh);

        FS.r_close(file);

        if (FAILED(_hr) && mesh_target)
            return sh;

        VERIFY(SUCCEEDED(_hr));

        if (FAILED(_hr) && fallback)
            goto fallback;

        CHECK_OR_EXIT(!FAILED(_hr), "Your video card doesn't meet game requirements.\n\nTry to lower game settings.");

        return sh;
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
} // namespace xray::render::RENDER_NAMESPACE
