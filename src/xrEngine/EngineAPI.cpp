
// EngineAPI.cpp: implementation of the CEngineAPI class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "EngineAPI.h"
#include "XR_IOConsole.h"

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
// The renderer modules beside the program, in the mode list's order: R4 (DirectX 11) first, the fallback. The program
// imports none of them: a module is loaded by name when one of its modes is chosen, so the modules of the modes not
// chosen - and the graphics interfaces they import - stay out of the process.
struct RendererModuleFile
{
    pcstr file;
    // GetRendererModule (Include/xrRender/xrRender.h) as the compiler names it
    pcstr entry;
    // the mode it offers where the hardware runs it, with its id; the hardware test runs when it is loaded
    pcstr mode;
    int modeIndex;
    HMODULE handle{};
    RendererModule* module{};
    bool tried{};
};

RendererModuleFile s_renderer_files[] =
{
    { "xrRender_R4.dll", "?GetRendererModule@render_r4@render@xray@@YAPEAVRendererModule@@XZ", "renderer_r4", 5 },
    { "xrRender_R5.dll", "?GetRendererModule@render_r5@render@xray@@YAPEAVRendererModule@@XZ", "renderer_r5", 7 },
    { "xrRender_R6.dll", "?GetRendererModule@render_r6@render@xray@@YAPEAVRendererModule@@XZ", "renderer_r6", 8 },
};

// The modes R4 offers besides its own for the -r2 and -r3 keys (and on hardware without feature level 11, where its
// own test finds them when it is loaded).
constexpr std::pair<pcstr, int> s_r4_debug_modes[] = { { "renderer_r2", 2 }, { "renderer_r2.5", 3 }, { "renderer_r3", 4 } };

bool renderer_file_path(const RendererModuleFile& file, string_path& path)
{
#if defined(XR_PLATFORM_WINDOWS)
    string_path program;
    const DWORD length = GetModuleFileNameA(nullptr, program, sizeof(program));
    if (!length || length >= sizeof(program))
        return false;
    if (char* slash = strrchr(program, '\\'))
        slash[1] = 0;
    strconcat(path, program, file.file);
    return true;
#else
    UNUSED(file, path);
    return false;
#endif
}

bool renderer_file_present(const RendererModuleFile& file)
{
#if defined(XR_PLATFORM_WINDOWS)
    string_path path;
    if (!renderer_file_path(file, path))
        return false;
    const DWORD attributes = GetFileAttributesA(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
#else
    UNUSED(file);
    return false;
#endif
}

RendererModule* load_renderer(RendererModuleFile& file)
{
#if defined(XR_PLATFORM_WINDOWS)
    if (file.tried)
        return file.module;
    file.tried = true;
    string_path path;
    if (!renderer_file_path(file, path))
        return nullptr;
    // The module's own folder first for what it imports, as for a module the program imported.
    file.handle = LoadLibraryExA(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!file.handle)
    {
        Msg("! Renderer module %s cannot be loaded (error %u)", file.file, GetLastError());
        return nullptr;
    }
    using GetModule = RendererModule* (*)();
    const auto get = reinterpret_cast<GetModule>(GetProcAddress(file.handle, file.entry));
    file.module = get ? get() : nullptr;
    if (!file.module)
        Msg("! Renderer module %s has no renderer", file.file);
    else
        Msg("* Renderer module %s loaded", file.file);
    return file.module;
#else
    UNUSED(file);
    return nullptr;
#endif
}
} // namespace

bool CEngineAPI::TryRenderMode(pcstr mode)
{
    const auto it = std::find_if(renderModes.begin(), renderModes.end(), [mode](const auto& pair)
    {
        return xr_strcmp(mode, pair.first) == 0;
    });
    if (it == renderModes.end())
        return false;
    RendererModule* module = load_renderer(s_renderer_files[it->second]);
    if (!module)
        return false;
    // The hardware test of the module (the mode list offered it unloaded), then the game's requirements (shaders).
    const auto& supported = module->ObtainSupportedModes();
    const bool offered = std::any_of(supported.begin(), supported.end(), [mode](const auto& pair)
    {
        return xr_strcmp(mode, pair.first) == 0;
    });
    if (!offered || !module->CheckGameRequirements())
        return false;
    selectedRenderer = module;
    return true;
}

void CEngineAPI::SelectRenderer()
{
    ZoneScoped;

    // User has some renderer selected, find it
    pcstr selected_mode = Console->GetString("renderer");
    TryRenderMode(selected_mode);

    // Renderer is either fully unsupported (hardware)
    // or we don't comply with it's requirements (e.g. shaders missing)
    if (!selectedRenderer)
    {
        // Select any suitable, module by module in the order of the mode list (R4 first), each module's modes in the
        // order its own test gives them: a module is loaded here only when the ones before it have none that runs.
        for (RendererModuleFile& file : s_renderer_files)
        {
            if (!renderer_file_present(file))
                continue;
            RendererModule* module = load_renderer(file);
            if (!module)
                continue;
            for (const auto& [mode, modeIndex] : module->ObtainSupportedModes())
            {
                if (!module->CheckGameRequirements())
                    break;
                selectedRenderer = module;
                selected_mode = mode;
                string64 buf;
                xr_sprintf(buf, "renderer %s", selected_mode);
                Console->Execute(buf);
                break;
            }
            if (selectedRenderer)
                break;
        }
    }

    R_ASSERT2(selectedRenderer, "Can't setup renderer");

    // Ask current renderer to setup GEnv
    selectedRenderer->SetupEnv(selected_mode);

    Log("Selected renderer:", selected_mode);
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

    ZoneScoped;

    // A mode is offered when its module is beside the program; the module's hardware test runs in the start that
    // chooses it, and a mode the hardware cannot run falls back there (SelectRenderer).
    const auto addMode = [this](pcstr mode, int modeIndex, u32 file)
    {
        renderModes[mode] = file;
        VidQualityToken.emplace_back(mode, modeIndex);
    };
    const bool r4Keys = strstr(Core.Params, "-r2") || strstr(Core.Params, "-r3");
    for (u32 file = 0; file < u32(std::size(s_renderer_files)); ++file)
    {
        if (GEnv.isDedicatedServer && file)
            break;
        if (!renderer_file_present(s_renderer_files[file]))
            continue;
        if (!file && r4Keys)
        {
            for (const auto& [mode, modeIndex] : s_r4_debug_modes)
                addMode(mode, modeIndex, file);
        }
        addMode(s_renderer_files[file].mode, s_renderer_files[file].modeIndex, file);
    }
    R_ASSERT2(!GEnv.isDedicatedServer || !renderModes.empty(), "Dedicated server needs xrRender to work");

    auto& modes = VidQualityToken;
    Msg("Available render modes[%d]:", modes.size());
    for (const auto& mode : modes)
    {
        if (mode.name)
            Log(mode.name);
    }
    modes.emplace_back(nullptr, -1);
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
