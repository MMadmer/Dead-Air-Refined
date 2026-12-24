#include "stdafx.h"

#include "Layers/Vulkan/Render/ResourceManager.h"
#include "Layers/Vulkan/Render/tss.h"
#include "Layers/Vulkan/Render/Blender.h"
#include "Layers/Vulkan/Render/Blender_Recorder.h"
#include "Layers/Vulkan/Render/ResourceManager_ScriptGuard.h"
#include "Layers/Vulkan/Render/SceneOutput.h"
//	adopt_compiler don't have = operator And it can't have = operator
#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_space.hpp"
#include "xrCore/Threading/ScopeLock.hpp"

#ifdef DEBUG
#define MDB Memory.dbg_check()
#else
#define MDB
#endif

namespace xray::render
{
class adopt_dx10options
{
public:
    bool _dx10_msaa_alphatest_atoc()
    {
        // Shader scripts of mods still ask; alpha-to-coverage passes are gone.
        return false;
    }

    LPCSTR _get_level()
    {
        const shared_str level_name = g_pWorld->name();
        return level_name.c_str();
    }
};

// wrapper
class adopt_dx10sampler
{
    CBlender_Compile* m_pC;
    u32 m_SI; // Sampler index

public:
    adopt_dx10sampler(CBlender_Compile* compiler, u32 SamplerIndex) : m_pC(compiler), m_SI(SamplerIndex)
    {
        if (u32(-1) == m_SI)
            m_pC = nullptr;
    }

    adopt_dx10sampler(const adopt_dx10sampler& other) : m_pC(other.m_pC), m_SI(other.m_SI)
    {
        if (u32(-1) == m_SI)
            m_pC = nullptr;
    }
};

class adopt_sampler
{
    CBlender_Compile* C;
    u32 stage; // Sampler index

public:
    adopt_sampler(CBlender_Compile* compiler, u32 _stage) : C(compiler), stage(_stage)
    {
        if (u32(-1) == stage)
            C = nullptr;
    }

    adopt_sampler(const adopt_sampler& other) : C(other.C), stage(other.stage)
    {
        if (u32(-1) == stage)
            C = nullptr;
    }

    adopt_sampler& _texture(LPCSTR texture)
    {
        if (C)
            C->i_Texture(stage, texture);
        return *this;
    }
    adopt_sampler& _projective(bool _b)
    {
        // Of the fixed-function pipeline: a shader divides by itself. The word stays for the scripts that say it.
        UNUSED(_b);
        return *this;
    }
    adopt_sampler& _clamp()
    {
        if (C)
            C->i_Address(stage, gvk::TADDRESS_CLAMP);
        return *this;
    }
    adopt_sampler& _wrap()
    {
        if (C)
            C->i_Address(stage, gvk::TADDRESS_WRAP);
        return *this;
    }
    adopt_sampler& _mirror()
    {
        if (C)
            C->i_Address(stage, gvk::TADDRESS_MIRROR);
        return *this;
    }
    adopt_sampler& _f_anisotropic()
    {
        if (C)
            C->i_Filter(stage, gvk::TEXF_ANISOTROPIC, gvk::TEXF_LINEAR, gvk::TEXF_ANISOTROPIC);
        return *this;
    }
    adopt_sampler& _f_trilinear()
    {
        if (C)
            C->i_Filter(stage, gvk::TEXF_LINEAR, gvk::TEXF_LINEAR, gvk::TEXF_LINEAR);
        return *this;
    }
    adopt_sampler& _f_bilinear()
    {
        if (C)
            C->i_Filter(stage, gvk::TEXF_LINEAR, gvk::TEXF_POINT, gvk::TEXF_LINEAR);
        return *this;
    }
    adopt_sampler& _f_linear()
    {
        if (C)
            C->i_Filter(stage, gvk::TEXF_LINEAR, gvk::TEXF_NONE, gvk::TEXF_LINEAR);
        return *this;
    }
    adopt_sampler& _f_none()
    {
        if (C)
            C->i_Filter(stage, gvk::TEXF_POINT, gvk::TEXF_NONE, gvk::TEXF_POINT);
        return *this;
    }
    adopt_sampler& _fmin_none()
    {
        if (C)
            C->i_Filter_Min(stage, gvk::TEXF_NONE);
        return *this;
    }
    adopt_sampler& _fmin_point()
    {
        if (C)
            C->i_Filter_Min(stage, gvk::TEXF_POINT);
        return *this;
    }
    adopt_sampler& _fmin_linear()
    {
        if (C)
            C->i_Filter_Min(stage, gvk::TEXF_LINEAR);
        return *this;
    }
    adopt_sampler& _fmin_aniso()
    {
        if (C)
            C->i_Filter_Min(stage, gvk::TEXF_ANISOTROPIC);
        return *this;
    }
    adopt_sampler& _fmip_none()
    {
        if (C)
            C->i_Filter_Mip(stage, gvk::TEXF_NONE);
        return *this;
    }
    adopt_sampler& _fmip_point()
    {
        if (C)
            C->i_Filter_Mip(stage, gvk::TEXF_POINT);
        return *this;
    }
    adopt_sampler& _fmip_linear()
    {
        if (C)
            C->i_Filter_Mip(stage, gvk::TEXF_LINEAR);
        return *this;
    }
    adopt_sampler& _fmag_none()
    {
        if (C)
            C->i_Filter_Mag(stage, gvk::TEXF_NONE);
        return *this;
    }
    adopt_sampler& _fmag_point()
    {
        if (C)
            C->i_Filter_Mag(stage, gvk::TEXF_POINT);
        return *this;
    }
    adopt_sampler& _fmag_linear()
    {
        if (C)
            C->i_Filter_Mag(stage, gvk::TEXF_LINEAR);
        return *this;
    }
};

#pragma warning(push)
#pragma warning(disable : 4512)
// wrapper
class adopt_compiler
{
    CBlender_Compile* C;
    bool& m_bFirstPass;

    void TryEndPass()
    {
        if (!m_bFirstPass)
            C->r_End();
        m_bFirstPass = false;
    }

public:
    adopt_compiler(CBlender_Compile* compiler, bool& bFirstPass) : C(compiler), m_bFirstPass(bFirstPass) { m_bFirstPass = true; }
    adopt_compiler(const adopt_compiler& other) : C(other.C), m_bFirstPass(other.m_bFirstPass) {}
    adopt_compiler& _options(int P, bool S)
    {
        C->SetParams(P, S);
        return *this;
    }
    adopt_compiler& _o_emissive(bool E)
    {
        C->SH->flags.bEmissive = E;
        return *this;
    }
    adopt_compiler& _o_distort(bool E)
    {
        C->SH->flags.bDistort = E;
        return *this;
    }
    adopt_compiler& _o_wmark(bool E)
    {
        C->SH->flags.bWmark = E;
        return *this;
    }
    adopt_compiler& _pass(LPCSTR vs, LPCSTR ps)
    {
        TryEndPass();
        C->r_Pass(vs, ps, true);
        return *this;
    }
    adopt_compiler& _passgs(LPCSTR vs, LPCSTR gs, LPCSTR ps)
    {
        TryEndPass();
        C->r_Pass(vs, gs, ps, true);
        return *this;
    }
    adopt_compiler& _fog(bool _fog)
    {
        // As above: the fog is the shader's own.
        UNUSED(_fog);
        return *this;
    }
    adopt_compiler& _zbuffer(bool _test, bool _write)
    {
        C->PassSET_ZB(_test, _write);
        return *this;
    }
    adopt_compiler& _blend(bool _blend, u32 abSRC, u32 abDST)
    {
        C->PassSET_ablend_mode(_blend, abSRC, abDST);
        return *this;
    }
    adopt_compiler& _aref(bool _aref, u32 aref)
    {
        C->PassSET_ablend_aref(_aref, aref);
        return *this;
    }
    adopt_compiler& _color_write_enable(bool cR, bool cG, bool cB, bool cA)
    {
        C->r_ColorWriteEnable(cR, cG, cB, cA);
        return *this;
    }
    adopt_sampler _sampler(LPCSTR _name)
    {
        u32 s = C->r_Sampler(_name, nullptr);
        return adopt_sampler(C, s);
    }

    // A sampler bound apart from its texture
    adopt_dx10sampler _dx10sampler(LPCSTR _name)
    {
        u32 s = C->r_dx11Sampler(_name);
        return adopt_dx10sampler(C, s);
    }
    adopt_compiler& _dx10texture(LPCSTR _resname, LPCSTR _texname)
    {
        // What a material of the scene reads of it. The name of the scene itself is the main menu's, whose picture is
        // finished.
        const scene_output::Picture picture = scene_output::picture_of(_texname);
        if (picture == scene_output::Picture::Opaque || picture == scene_output::Picture::Traced)
            C->r_SceneTexture(_resname, _texname);
        else
            C->r_dx11Texture(_resname, _texname);
        return *this;
    }
    adopt_compiler& _dx10Stencil(bool Enable, u32 Func, u32 Mask, u32 WriteMask, u32 Fail, u32 Pass, u32 ZFail)
    {
        C->r_Stencil(Enable, Func, Mask, WriteMask, Fail, Pass, ZFail);
        return *this;
    }
    adopt_compiler& _dx10StencilRef(u32 Ref)
    {
        C->r_StencilRef(Ref);
        return *this;
    }
    adopt_compiler& _dx10CullMode(u32 Ref)
    {
        C->r_CullMode((gvk::LegacyCull)Ref);
        return *this;
    }
    adopt_compiler& _dx10ATOC(bool Enable)
    {
        C->RS.SetRS(XRDX11RS_ALPHATOCOVERAGE, Enable);
        return *this;
    }
    adopt_compiler& _dx10ZFunc(u32 Func)
    {
        C->RS.SetRS(gvk::RS_ZFUNC, Func);
        return *this;
    }

    adopt_dx10options _dx10Options() { return adopt_dx10options(); };
};
#pragma warning(pop)

class adopt_blend
{
public:
};

class adopt_cmp_func
{
public:
};

class adopt_stencil_op
{
public:
};

// export
void CResourceManager::LS_Load()
{
    // clang-format off
    auto exporterFunc = [](lua_State* luaState)
    {
        using namespace luabind;
        using namespace luabind::policy;

        module(luaState)
        [
            class_<adopt_dx10options>("_dx10options")
               .def("dx10_msaa_alphatest_atoc", &adopt_dx10options::_dx10_msaa_alphatest_atoc)
			   .def("getLevel", &adopt_dx10options::_get_level)
               //.def("",					&adopt_dx10options::_dx10Options		),	// returns options-object
            ,

            class_<adopt_dx10sampler>("_dx10sampler"),

            class_<adopt_sampler>("_sampler")
                .def("texture",       &adopt_sampler::_texture,       return_reference_to<1>())
                .def("project",       &adopt_sampler::_projective,    return_reference_to<1>())
                .def("clamp",         &adopt_sampler::_clamp,         return_reference_to<1>())
                .def("wrap",          &adopt_sampler::_wrap,          return_reference_to<1>())
                .def("mirror",        &adopt_sampler::_mirror,        return_reference_to<1>())
                .def("f_anisotropic", &adopt_sampler::_f_anisotropic, return_reference_to<1>())
                .def("f_trilinear",   &adopt_sampler::_f_trilinear,   return_reference_to<1>())
                .def("f_bilinear",    &adopt_sampler::_f_bilinear,    return_reference_to<1>())
                .def("f_linear",      &adopt_sampler::_f_linear,      return_reference_to<1>())
                .def("f_none",        &adopt_sampler::_f_none,        return_reference_to<1>())
                .def("fmin_none",     &adopt_sampler::_fmin_none,     return_reference_to<1>())
                .def("fmin_point",    &adopt_sampler::_fmin_point,    return_reference_to<1>())
                .def("fmin_linear",   &adopt_sampler::_fmin_linear,   return_reference_to<1>())
                .def("fmin_aniso",    &adopt_sampler::_fmin_aniso,    return_reference_to<1>())
                .def("fmip_none",     &adopt_sampler::_fmip_none,     return_reference_to<1>())
                .def("fmip_point",    &adopt_sampler::_fmip_point,    return_reference_to<1>())
                .def("fmip_linear",   &adopt_sampler::_fmip_linear,   return_reference_to<1>())
                .def("fmag_none",     &adopt_sampler::_fmag_none,     return_reference_to<1>())
                .def("fmag_point",    &adopt_sampler::_fmag_point,    return_reference_to<1>())
                .def("fmag_linear",   &adopt_sampler::_fmag_linear,   return_reference_to<1>()),

            class_<adopt_compiler>("_compiler")
                .def(constructor<const adopt_compiler&>())
                .def("begin",                  &adopt_compiler::_pass,       return_reference_to<1>())
                .def("begin",                  &adopt_compiler::_passgs,     return_reference_to<1>())
                .def("sorting",                &adopt_compiler::_options,    return_reference_to<1>())
                .def("emissive",               &adopt_compiler::_o_emissive, return_reference_to<1>())
                .def("distort",                &adopt_compiler::_o_distort,  return_reference_to<1>())
                .def("wmark",                  &adopt_compiler::_o_wmark,    return_reference_to<1>())
                .def("fog",                    &adopt_compiler::_fog,        return_reference_to<1>())
                .def("zb",                     &adopt_compiler::_zbuffer,         return_reference_to<1>())
                .def("blend",                  &adopt_compiler::_blend,      return_reference_to<1>())
                .def("aref",                   &adopt_compiler::_aref,       return_reference_to<1>())
                //	For compatibility only
                .def("dx10color_write_enable", &adopt_compiler::_color_write_enable, return_reference_to<1>())
                .def("color_write_enable",     &adopt_compiler::_color_write_enable, return_reference_to<1>())
                .def("dx10texture",            &adopt_compiler::_dx10texture,        return_reference_to<1>())
                .def("dx10stencil",            &adopt_compiler::_dx10Stencil,        return_reference_to<1>())
                .def("dx10stencil_ref",        &adopt_compiler::_dx10StencilRef,     return_reference_to<1>())
                .def("dx10cullmode",           &adopt_compiler::_dx10CullMode,       return_reference_to<1>())
                .def("dx10atoc",               &adopt_compiler::_dx10ATOC,           return_reference_to<1>())
                .def("dx10zfunc",              &adopt_compiler::_dx10ZFunc,          return_reference_to<1>())

                .def("sampler",                &adopt_compiler::_sampler)      // returns sampler-object
                .def("dx10sampler",            &adopt_compiler::_dx10sampler)  // returns sampler-object
                .def("dx10Options",            &adopt_compiler::_dx10Options), // returns options-object

            class_<adopt_blend>("blend")
                .enum_("blend")
                [
                    value("zero",         int(gvk::LEGACY_BLEND_ZERO)),
                    value("one",          int(gvk::LEGACY_BLEND_ONE)),
                    value("srccolor",     int(gvk::LEGACY_BLEND_SRCCOLOR)),
                    value("invsrccolor",  int(gvk::LEGACY_BLEND_INVSRCCOLOR)),
                    value("srcalpha",     int(gvk::LEGACY_BLEND_SRCALPHA)),
                    value("invsrcalpha",  int(gvk::LEGACY_BLEND_INVSRCALPHA)),
                    value("destalpha",    int(gvk::LEGACY_BLEND_DESTALPHA)),
                    value("invdestalpha", int(gvk::LEGACY_BLEND_INVDESTALPHA)),
                    value("destcolor",    int(gvk::LEGACY_BLEND_DESTCOLOR)),
                    value("invdestcolor", int(gvk::LEGACY_BLEND_INVDESTCOLOR)),
                    value("srcalphasat",  int(gvk::LEGACY_BLEND_SRCALPHASAT))
                ],

            class_<adopt_cmp_func>("cmp_func")
                .enum_("cmp_func")
                [
                    value("never",        int(gvk::CMP_NEVER)),
                    value("less",         int(gvk::CMP_LESS)),
                    value("equal",        int(gvk::CMP_EQUAL)),
                    value("lessequal",    int(gvk::CMP_LESSEQUAL)),
                    value("greater",      int(gvk::CMP_GREATER)),
                    value("notequal",     int(gvk::CMP_NOTEQUAL)),
                    value("greaterequal", int(gvk::CMP_GREATEREQUAL)),
                    value("always",       int(gvk::CMP_ALWAYS))
                ],

            class_<adopt_stencil_op>("stencil_op")
                .enum_("stencil_op")
                [
                    value("keep",    int(gvk::LEGACY_STENCILOP_KEEP)),
                    value("zero",    int(gvk::LEGACY_STENCILOP_ZERO)),
                    value("replace", int(gvk::LEGACY_STENCILOP_REPLACE)),
                    value("incrsat", int(gvk::LEGACY_STENCILOP_INCRSAT)),
                    value("decrsat", int(gvk::LEGACY_STENCILOP_DECRSAT)),
                    value("invert",  int(gvk::LEGACY_STENCILOP_INVERT)),
                    value("incr",    int(gvk::LEGACY_STENCILOP_INCR)),
                    value("decr",    int(gvk::LEGACY_STENCILOP_DECR))
                ]
        ];
    };
    // clang-format on

    ScriptEngine.init(exporterFunc, false);
    // load shaders
    const char* shaderPath = RImplementation.getShaderPath();
    xr_vector<char*>* folder = FS.file_list_open("$game_shaders$", shaderPath, FS_ListFiles | FS_RootOnly);
    VERIFY(folder);
    for (u32 it = 0; it < folder->size(); it++)
    {
        string_path namesp, fn;
        xr_strcpy(namesp, (*folder)[it]);
        if (!strext(namesp) || 0 != xr_strcmp(strext(namesp), ".s"))
            continue;
        *strext(namesp) = 0;
        if (0 == namesp[0])
            xr_strcpy(namesp, ScriptEngine.GlobalNamespace);
        strconcat(sizeof(fn), fn, shaderPath, (*folder)[it]);
        FS.update_path(fn, "$game_shaders$", fn);
        ScriptEngine.load_file_into_namespace(fn, namesp);
    }
    FS.file_list_close(folder);
}

void CResourceManager::LS_Unload() { ScriptEngine.unload(); }
BOOL CResourceManager::_lua_HasShader(LPCSTR s_shader)
{
    string256 undercorated;
    for (int i = 0, l = xr_strlen(s_shader) + 1; i < l; i++)
        undercorated[i] = ('\\' == s_shader[i]) ? '_' : s_shader[i];

    ScopeLock scope(&ScriptEngineLock);
    return ScriptEngine.object(undercorated, "normal", LUA_TFUNCTION) ||
        ScriptEngine.object(undercorated, "l_special", LUA_TFUNCTION);
}

Shader* CResourceManager::_lua_Create(LPCSTR d_shader, LPCSTR s_textures)
{
    CBlender_Compile C;
    Shader S;

    // undecorate
    string256 undercorated;
    for (int i = 0, l = xr_strlen(d_shader) + 1; i < l; i++)
        undercorated[i] = ('\\' == d_shader[i]) ? '_' : d_shader[i];
    LPCSTR s_shader = undercorated;

    // Access to template
    C.BT = nullptr;
    C.bDetail = FALSE;

    // Prepare
    _ParseList(C.L_textures, s_textures);
    C.detail_texture = nullptr;
    C.detail_scaler = nullptr;

    {
        // Held by RAII: a throwing shader script used to leak this lock and hang every later compile
        ScopeLock scriptScope(&ScriptEngineLock);

        // Compile element	(LOD0 - HQ)
        if (ScriptEngine.object(s_shader, "normal_hq", LUA_TFUNCTION))
        {
            // Analyze possibility to detail this shader
            C.iElement = 0;
            C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);

            if (C.bDetail)
                S.E[0] = C._lua_Compile(s_shader, "normal_hq");
            else
                S.E[0] = C._lua_Compile(s_shader, "normal");
        }
        else
        {
            if (ScriptEngine.object(s_shader, "normal", LUA_TFUNCTION))
            {
                C.iElement = 0;
                C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
                S.E[0] = C._lua_Compile(s_shader, "normal");
            }
        }

        // Compile element	(LOD1)
        if (ScriptEngine.object(s_shader, "normal", LUA_TFUNCTION))
        {
            C.iElement = 1;
            C.bDetail = m_textures_description.GetDetailTexture(C.L_textures[0], C.detail_texture, C.detail_scaler);
            S.E[1] = C._lua_Compile(s_shader, "normal");
        }

        // Compile element
        if (ScriptEngine.object(s_shader, "l_point", LUA_TFUNCTION))
        {
            C.iElement = 2;
            C.bDetail = FALSE;
            S.E[2] = C._lua_Compile(s_shader, "l_point");
        }

        // Compile element
        if (ScriptEngine.object(s_shader, "l_spot", LUA_TFUNCTION))
        {
            C.iElement = 3;
            C.bDetail = FALSE;
            S.E[3] = C._lua_Compile(s_shader, "l_spot");
        }

        // Compile element
        if (ScriptEngine.object(s_shader, "l_special", LUA_TFUNCTION))
        {
            C.iElement = 4;
            C.bDetail = FALSE;
            S.E[4] = C._lua_Compile(s_shader, "l_special");
        }
    }

    // An element that threw is missing entirely, so the shader would publish holes the render graph
    // dereferences. Reuse the stub the missing-shader path already relies on.
    if (C.bScriptFailed)
    {
        constexpr pcstr fallbackShader = "stub_default";
        if (0 != xr_strcmp(s_shader, fallbackShader) && _lua_HasShader(fallbackShader))
        {
            Msg("! shader [%s] replaced with [%s] after a script failure", s_shader, fallbackShader);
            return _lua_Create(fallbackShader, s_textures);
        }
        FATAL_F("Shader script [%s] failed and no usable fallback exists", s_shader);
    }

    return _CreateShader(std::move(S));
}

ShaderElement* CBlender_Compile::_lua_Compile(LPCSTR namesp, LPCSTR name)
{
    using namespace luabind;

    ShaderElement E;
    SH = &E;
    RS.Invalidate();

    // Compile
    LPCSTR t_0 = L_textures[0].c_str() ? L_textures[0].c_str() : "null";
    LPCSTR t_1 = (L_textures.size() > 1) ? L_textures[1].c_str() : "null";
    LPCSTR t_d = detail_texture ? detail_texture : "null";

    // Namespace lookup, functor cast and the script body all report failures as C++ exceptions;
    // uncaught they mean terminate, i.e. process loss without a stack, a message or a log line.
    const bool compiled = run_shader_script(RImplementation.Resources->ScriptEngine.lua(), namesp, name, iElement,
        [&]
        {
            const object shader = RImplementation.Resources->ScriptEngine.name_space(namesp);
            const functor<void> element = (object)shader[name];
            bool bFirstPass = false;
            adopt_compiler ac = adopt_compiler(this, bFirstPass);
            element(ac, t_0, t_1, t_d);
        });

    if (!compiled)
    {
        bScriptFailed = true;
        return nullptr;
    }

    r_End();
    ShaderElement* _r = RImplementation.Resources->_CreateElement(std::move(E));
    return _r;
}
} // namespace xray::render
