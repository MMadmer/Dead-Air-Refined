// What the game gives the engine (xrEngine/EngineAPI.h).

#include "StdAfx.h"

#include "GamePersistent.h"
#include "object_factory.h"
#include "xms_game.h"

#include "xrEngine/xr_level_controller.h"
#include "xrEngine/profiler.h"

#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_styles.h"

void CCC_RegisterCommands();

extern float g_fTimeFactor;

namespace xrGame
{
IFactoryObject* CreateObject(CLASS_ID clsid)
{
    IFactoryObject* object = object_factory().client_object(clsid);
    if (!object)
        return nullptr;
    // XXX nitrocaster XRFACTORY: set clsid during factory initialization
    object->GetClassId() = clsid;
    return object;
}

void Initialize()
{
    g_fTimeFactor = pSettings->r_float("alife", "time_factor"); // XXX: find a better place

    // Fill ui style token
    UIStyles = xr_new<UIStyleManager>();
    // register console commands
    CCC_RegisterCommands();
    // register localization
    StringTable().Init();
    // keyboard binding
    CCC_RegisterInput(); // XXX: Move to xrEngine
    // last: every stock command exists now, so a module's command can only take a free name
    XmsGame::RegisterModuleCommands();
#ifdef DEBUG
    g_profiler = xr_new<CProfiler>();
#endif

    ImGui::SetAllocatorFunctions(
        [](size_t size, void* /*user_data*/)
        {
            return xr_malloc(size);
        },
        [](void* ptr, void* /*user_data*/)
        {
            xr_free(ptr);
        }
    );
    ImGui::SetCurrentContext(Device.GetImGuiContext());
}

void Finalize()
{
    XmsGame::UnregisterModuleCommands();
    xr_delete(UIStyles);
    StringTable().Destroy();
    CCC_DeregisterInput(); // XXX: Remove if possible

#ifdef DEBUG
    xr_delete(g_profiler);
#endif
}

IGame_Persistent* CreatePersistent()
{
    object_factory(); // XXX: remove this call
    return xr_new<CGamePersistent>();
}
} // namespace xrGame
