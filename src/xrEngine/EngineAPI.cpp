
// EngineAPI.cpp: implementation of the CEngineAPI class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "EngineAPI.h"
#include "renderer_required.h"

#include "xrCore/xr_token.h"

#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrScriptEngine/script_space.hpp"

extern xr_vector<xr_token> VidQualityToken;

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CEngineAPI::CEngineAPI()
{
    pCreate = [](CLASS_ID) -> IFactoryObject*
    {
        return nullptr;
    };

    pDestroy = [](IFactoryObject* p)
    {
        R_ASSERT2(p == nullptr, "Attempting to release an object that shouldn't be allocated");
    };
}

CEngineAPI::~CEngineAPI()
{
    VidQualityToken.clear();
}

bool is_enough_address_space_available()
{
#if defined(XR_PLATFORM_WINDOWS)
    SYSTEM_INFO system_info;
    GetSystemInfo(&system_info);
    return (*(u32*)&system_info.lpMaximumApplicationAddress) > 0x90000000;
#else
    return true; // In Linux allocated memory limited only by pointer size
#endif
}

namespace
{
// The renderer module beside the program (Vulkan, the game's one), loaded by name. Its entry point,
// GetRendererModule (Include/xrRender/xrRender.h), as the compiler names it.
constexpr pcstr RENDERER_FILE = "xrRender_R6.dll";
constexpr pcstr RENDERER_ENTRY = "?GetRendererModule@render_r6@render@xray@@YAPEAVRendererModule@@XZ";
// The mode of the "renderer" command with its id: scripts compare renderer ids, anything from 4 up takes the R3+ paths.
constexpr pcstr RENDERER_MODE = "renderer_r6";
constexpr int RENDERER_MODE_ID = 8;

RendererModule* load_renderer()
{
#if defined(XR_PLATFORM_WINDOWS)
    string_path path;
    const DWORD length = GetModuleFileNameA(nullptr, path, sizeof(path));
    if (!length || length >= sizeof(path))
        return nullptr;
    if (char* slash = strrchr(path, '\\'))
        slash[1] = 0;
    xr_strcat(path, RENDERER_FILE);
    // The module's own folder first for what it imports, as for a module the program imported.
    const HMODULE handle = LoadLibraryExA(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!handle)
    {
        Msg("! Renderer module %s cannot be loaded (error %u)", RENDERER_FILE, GetLastError());
        return nullptr;
    }
    using GetModule = RendererModule* (*)();
    const auto get = reinterpret_cast<GetModule>(GetProcAddress(handle, RENDERER_ENTRY));
    RendererModule* module = get ? get() : nullptr;
    if (module)
        Msg("* Renderer module %s loaded", RENDERER_FILE);
    else
        Msg("! Renderer module %s has no renderer", RENDERER_FILE);
    return module;
#else
    return nullptr;
#endif
}
} // namespace

void CEngineAPI::SelectRenderer()
{
    ZoneScoped;

    RendererModule* module = load_renderer();
    if (!module)
    {
        string256 details;
        xr_sprintf(details, "%s cannot be loaded", RENDERER_FILE);
        renderer_files_damaged(details);
    }
    // The module's hardware test: an adapter that runs Vulkan 1.3 with what the renderer needs.
    if (module->ObtainSupportedModes().empty())
        renderer_vulkan_required(module->UnavailableReason());
    if (!module->CheckGameRequirements())
        renderer_files_damaged("the renderer's shaders are missing");

    selectedRenderer = module;
    selectedRenderer->SetupEnv(RENDERER_MODE);
    Log("Selected renderer:", RENDERER_MODE);
}

void CEngineAPI::Initialize(GameModule* game)
{
    ZoneScoped;

    SelectRenderer();

    if (game)
    {
        gameModule = game;
        gameModule->initialize(pCreate, pDestroy);
        R_ASSERT(pCreate);
        R_ASSERT(pDestroy);
    }
}

void CEngineAPI::Destroy()
{
    ZoneScoped;

    if (gameModule)
        gameModule->finalize();

    selectedRenderer = nullptr;

    pCreate = nullptr;
    pDestroy = nullptr;

    XRC.r_clear_compact();
}

void CEngineAPI::CreateRendererList()
{
    if (!VidQualityToken.empty())
        return;
    VidQualityToken.emplace_back(RENDERER_MODE, RENDERER_MODE_ID);
    VidQualityToken.emplace_back(nullptr, -1);
}

struct CEngineAPIExport
{
    // Not in CEngineAPI directly due to linking problems with xrCDB
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void CEngineAPIExport::script_register(lua_State* luaState)
{
    using namespace luabind;
    module(luaState)
    [
        def("is_enough_address_space_available", &is_enough_address_space_available),
        def("xrRender_test_r2_hw", +[](){ return true; })
    ];
}
