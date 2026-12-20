#include "stdafx.h"

#include "RenderBase.h"
#include "DrawUtilities.h"
#include "dxUIRender.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/PerformanceAlert.hpp"
#include "xrEngine/da_loading_presenter.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "da_temporal.h"
#include "da_texture_stream.h"
#include "Layers/Vulkan/Deferred/da_streamline.h"
#include "Layers/Vulkan/Deferred/da_framegen.h"
#include "Layers/Vulkan/Deferred/da_offload.h"
#include "da_menu_frame.h"

#if defined(XR_PLATFORM_WINDOWS) || defined(XR_PLATFORM_LINUX) || defined(XR_PLATFORM_APPLE)
#   ifndef MASTER_GOLD
#       define USE_RENDERDOC
#   endif
#endif

#ifdef USE_RENDERDOC
#include <renderdoc/renderdoc_app.h>
#endif

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
void accumulate_render_element(R_statistics_element& destination, const R_statistics_element& source)
{
    destination.verts += source.verts;
    destination.dips += source.dips;
}

void accumulate_backend_stats(CBackend::_stats& destination, const CBackend::_stats& source)
{
    destination.render.calls += source.render.calls;
    destination.render.verts += source.render.verts;
    destination.render.polys += source.render.polys;
    destination.compute.calls += source.compute.calls;
    destination.compute.groups_x += source.compute.groups_x;
    destination.compute.groups_y += source.compute.groups_y;
    destination.compute.groups_z += source.compute.groups_z;
    destination.vs += source.vs;
    destination.ps += source.ps;
    destination.gs += source.gs;
    destination.hs += source.hs;
    destination.ds += source.ds;
    destination.cs += source.cs;
    destination.pp += source.pp;
    destination.decl += source.decl;
    destination.vb += source.vb;
    destination.ib += source.ib;
    destination.states += source.states;
    destination.textures += source.textures;
    destination.matrices += source.matrices;
    destination.constants += source.constants;
    destination.xforms += source.xforms;
    destination.target_rt += source.target_rt;
    destination.target_zb += source.target_zb;

    accumulate_render_element(destination.r.s_static, source.r.s_static);
    accumulate_render_element(destination.r.s_flora, source.r.s_flora);
    accumulate_render_element(destination.r.s_flora_lods, source.r.s_flora_lods);
    accumulate_render_element(destination.r.s_details, source.r.s_details);
    accumulate_render_element(destination.r.s_ui, source.r.s_ui);
    accumulate_render_element(destination.r.s_dynamic, source.r.s_dynamic);
    accumulate_render_element(destination.r.s_dynamic_sw, source.r.s_dynamic_sw);
    accumulate_render_element(destination.r.s_dynamic_inst, source.r.s_dynamic_inst);
    accumulate_render_element(destination.r.s_dynamic_1B, source.r.s_dynamic_1B);
    accumulate_render_element(destination.r.s_dynamic_2B, source.r.s_dynamic_2B);
    accumulate_render_element(destination.r.s_dynamic_3B, source.r.s_dynamic_3B);
    accumulate_render_element(destination.r.s_dynamic_4B, source.r.s_dynamic_4B);
}
} // namespace

#ifdef USE_RENDERDOC
RENDERDOC_API_1_0_0* g_renderdoc_api;
#endif

// r__gpu_capture: the next frame into a RenderDoc capture, where RenderDoc runs in the process (QA scripts).
bool da_renderdoc_capture()
{
#ifdef USE_RENDERDOC
    if (!g_renderdoc_api)
        return false;
    g_renderdoc_api->TriggerCapture();
    return true;
#else
    return false;
#endif
}

void CRenderBase::setGamma(float fGamma)
{
    m_Gamma.Gamma(fGamma);
}

void CRenderBase::setBrightness(float fGamma)
{
    m_Gamma.Brightness(fGamma);
}

void CRenderBase::setContrast(float fGamma)
{
    m_Gamma.Contrast(fGamma);
}

void CRenderBase::updateGamma()
{
    m_Gamma.Update();
}

void CRenderBase::OnDeviceDestroy(bool bKeepTextures)
{
    if (!GEnv.isDedicatedServer)
    {
        UIRenderImpl.DestroyUIGeom();
        DUImpl.OnDeviceDestroy();
        m_PortalFadeGeom.destroy();
        m_PortalFadeShader.destroy();
        m_SelectionShader.destroy();
        m_WireShader.destroy();
    }
    destroy();

    Resources->OnDeviceDestroy(bKeepTextures);
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.OnDeviceDestroy();
    }

    // Quad
    QuadIB.Release();

    // streams
    Index.Destroy();
    Vertex.Destroy();
}

void CRenderBase::Destroy()
{
    xr_delete(Resources);
    HW.DestroyDevice();
}

void CRenderBase::Reset(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2)
{
    ZoneScoped;
#if defined(DEBUG)
    _SHOW_REF("*ref -CRenderDevice::ResetTotal: DeviceREF:", HW.pDevice);
#endif // DEBUG

    reset_begin();
    Memory.mem_compact();

    HW.Reset();

    std::tie(dwWidth, dwHeight) = HW.GetSurfaceSize();
    fWidth_2 = float(dwWidth / 2);
    fHeight_2 = float(dwHeight / 2);

    Resources->reset_end();

    // create everything, renderer may use
    reset_end();

#ifndef MASTER_GOLD
    Resources->Dump(true);
#endif

#if defined(DEBUG)
    _SHOW_REF("*ref +CRenderDevice::ResetTotal: DeviceREF:", HW.pDevice);
#endif
}

void CRenderBase::ObtainRequiredWindowFlags(u32& windowFlags)
{
    HW.SetPrimaryAttributes(windowFlags);
}

void CRenderBase::SetupStates()
{
    HW.Caps.Update();
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.SetupStates();
    }
}

void CRenderBase::OnDeviceCreate(const char* shName)
{
    ZoneScoped;

    // Signal everyone - device created

    // streams
    Vertex.Create();
    Index.Create();

    CreateQuadIB();

    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.context_id = id;
        contexts_pool[id].cmd_list.OnDeviceCreate();
    }
    m_Gamma.Update();
    Resources->OnDeviceCreate(shName);
    Resources->CompatibilityCheck();
    create();
    if (!GEnv.isDedicatedServer)
    {
        m_WireShader.create("editor" DELIMITER "wire");
        m_SelectionShader.create("editor" DELIMITER "selection");
        m_PortalFadeShader.create("portal");
        m_PortalFadeGeom.create(FVF::F_L, RImplementation.Vertex.Buffer(), 0);
        UIRenderImpl.CreateUIGeom();
    }
}

void CRenderBase::Create(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2)
{
    ZoneScoped;

#if defined(USE_RENDERDOC)
    if (!g_renderdoc_api)
    {
        HMODULE hModule = GetModuleHandleA("renderdoc.dll");
        if (hModule == 0)
        {
            hModule = LoadLibraryA("renderdoc.dll");
        }

        if (hModule)
        {
            auto const RENDERDOC_GetAPI =
                reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(hModule, "RENDERDOC_GetAPI"));
            auto const Result =
                RENDERDOC_GetAPI(eRENDERDOC_API_Version_1_0_0, reinterpret_cast<void**>(&g_renderdoc_api));
            if (Result == 1)
            {
                g_renderdoc_api->UnloadCrashHandler();

                string_path FolderName;
                FS.update_path(FolderName, "$app_data_root$", "captures\\grizzly");
                g_renderdoc_api->SetCaptureFilePathTemplate(FolderName);

                RENDERDOC_InputButton CaptureButton[] = {eRENDERDOC_Key_PrtScrn};
                g_renderdoc_api->SetCaptureKeys(CaptureButton, ARRAYSIZE(CaptureButton));

                g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_AllowVSync, 0);
                g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_DebugOutputMute, 0);

                g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_RefAllResources, 0);
                g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_CaptureCallstacks, 1);
                // Captures for timing replay: no API validation (it needs the validation layers on Vulkan).
                g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_VerifyBufferAccess, 0);
                g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_APIValidation, 0);
                g_renderdoc_api->SetCaptureOptionU32(eRENDERDOC_Option_CaptureAllCmdLists, 1);
            }
        }
    }
#endif

    HW.CreateDevice(hWnd);

    std::tie(dwWidth, dwHeight) = HW.GetSurfaceSize();

    fWidth_2 = float(dwWidth / 2);
    fHeight_2 = float(dwHeight / 2);
    Resources = xr_new<CResourceManager>();
    // the loading screen's presenter shares the device: it gets ready beside the game's start
    da_loading_presenter_prepare();
}

void CRenderBase::overdrawBegin()
{
    RCache.dbg_OverdrawBegin();
}

void CRenderBase::overdrawEnd()
{
    RCache.dbg_OverdrawEnd();
}

void CRenderBase::DeferredLoad(bool E)
{
    Resources->DeferredLoad(E);
}
void CRenderBase::ResourcesDeferredUpload()
{
    Resources->DeferredUpload();
}
void CRenderBase::ResourcesDeferredUnload()
{
    Resources->DeferredUnload();
}
void CRenderBase::ResourcesGetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps)
{
    if (Resources)
        Resources->_GetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);
}

void CRenderBase::ResourcesStoreNecessaryTextures()
{
    Resources->StoreNecessaryTextures();
}
void CRenderBase::ResourcesDumpMemoryUsage()
{
    Resources->_DumpMemoryUsage();
}
DeviceState CRenderBase::GetDeviceState()
{
    return HW.GetDeviceState();
}

bool CRenderBase::GetForceGPU_REF()
{
    return HW.Caps.bForceGPU_REF;
}
u32 CRenderBase::GetCacheStatPolys()
{
    u32 polygons{};
    for (u32 id = 0; id < R__NUM_CONTEXTS; ++id)
        polygons += contexts_pool[id].cmd_list.stat.render.polys;
    return polygons;
}
void CRenderBase::Begin()
{
    HW.BeginScene();
    for (u32 id = 0; id < R__NUM_PARALLEL_CONTEXTS; ++id)
        ZeroMemory(&contexts_pool[id].cmd_list.stat, sizeof(contexts_pool[id].cmd_list.stat));
    auto& immediate = get_imm_context().cmd_list;
    immediate.OnFrameBegin();
    immediate.set_CullMode(CULL_CW);
    immediate.set_CullMode(CULL_CCW);
    Vertex.Flush();
    Index.Flush();
    if (HW.Caps.SceneMode)
        overdrawBegin();
}

void CRenderBase::Clear()
{
    RCache.ClearZB(RCache.get_ZB(), 1.0f, 0);
    if (psDeviceFlags.test(rsClearBB))
    {
        RCache.ClearRT(RCache.get_RT(), {}); // black
    }
}

void CRenderBase::End()
{
    if (HW.Caps.SceneMode)
        overdrawEnd();
    get_imm_context().cmd_list.OnFrameEnd();

    // we're done with rendering
    cleanup_contexts();

    {
        CGpuTimerScope gpu_present_prep(CGpuTimers::PresentPrep);
        // the game's frame under the pause menu ($user$game_frame), as it is about to be shown
        da_menu_frame_capture();
        // A frame nothing prepared (menu, loading screen) is shown without a generated one.
        da_framegen_present();
    }
    // The GPU timers' frame ends here when it logs its anatomy: the UI drawn after the render is in it.
    GpuTimers.FramePresent();
    HW.EndScene();
    OnFrameMarker(FrameMarker::PresentStart);
    HW.Present();
    OnFrameMarker(FrameMarker::PresentEnd);
}

void CRenderBase::OnFrameMarker(FrameMarker marker)
{
    da_offload_frame_marker(marker);
    da_streamline_frame_marker(marker);
}

// Once per frame, after the frame's work and before the engine's limiter.
bool CRenderBase::OwnFrameLimit(u32 /*fpsLimit*/)
{
    da_offload_frame_done();
    return false;
}

u32 CRenderBase::VsyncFrameLimit() const { return da_streamline_vsync_limit(); }

void CRenderBase::ResourcesDestroyNecessaryTextures()
{
    // What the precache's frames bound comes whole before the screen shows.
    da_texture_stream_flush();
    Resources->DestroyNecessaryTextures();
    // The device calls this as a level's precache ends, behind the loading screen: what the precache created joins
    // the prewarm, and the pipelines built so far go to disk.
    HW.PrewarmPipelines();
    HW.SavePipelines();
}

void CRenderBase::PrewarmPipelines() { HW.PrewarmPipelines(); }
void CRenderBase::ClearTarget()
{
    RCache.ClearRT(RCache.get_RT(), {}); // black
}

void CRenderBase::SetCacheXform(Fmatrix& mView, Fmatrix& mProject)
{
    // The scene is drawn through the jittered projection while TAA or an upscaler runs; the
    // matrix the engine keeps (culling, cascades, gameplay) stays as it is.
    const Fmatrix project = da_jitter_project(mProject);
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.set_xform_view(mView);
        contexts_pool[id].cmd_list.set_xform_project(project);
        // The motion vectors' view-projections, unjittered (da_temporal_frame_begin made them).
        contexts_pool[id].cmd_list.xforms.set_VP_motion(da_vp_nojit(), da_vp_prev());
    }
}

bool CRenderBase::HWSupportsShaderYUV2RGB()
{
    u32 v_dev = CAP_VERSION(HW.Caps.raster_major, HW.Caps.raster_minor);
    u32 v_need = CAP_VERSION(2, 0);
    return v_dev >= v_need;
}

void CRenderBase::OnAssetsChanged()
{
    ZoneScoped;
    Resources->m_textures_description.UnLoad();
    Resources->m_textures_description.Load();
}

xrImTextureData CRenderBase::GetImGuiTextureId(pcstr texture_name)
{
    const auto texture = Resources->_CreateTexture(texture_name);
    return
    {
        texture->GetImTextureID(),
        {
            (float)texture->get_Width(),
            (float)texture->get_Height()
        }
    };
}

void CRenderBase::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    BasicStats.FrameEnd();
    auto renderTotal = Device.GetStats().RenderTotal.result;
    CBackend::_stats combinedStats{};
    for (u32 id = 0; id < R__NUM_CONTEXTS; ++id)
        accumulate_backend_stats(combinedStats, contexts_pool[id].cmd_list.stat);
#define PPP(a) (100.f * float(a) / renderTotal)
    font.OutNext("*** RENDER:   %2.2fms", renderTotal);
    // GPU pass timing (timestamp queries, ~3 frames old). "n/a" until the first readback or
    // while the GPU clock is disjoint.
    if (GpuTimers.enabled())
    {
        if (GpuTimers.valid())
        {
            font.OutNext("GPU frame:    %2.2fms", GpuTimers.ms(CGpuTimers::Frame));
            font.OutNext("- scene:      %2.2fms", GpuTimers.ms(CGpuTimers::Scene));
            font.OutNext("- sun:        %2.2fms", GpuTimers.ms(CGpuTimers::Sun));
            font.OutNext("- lights:     %2.2fms", GpuTimers.ms(CGpuTimers::Lights));
            font.OutNext("- clouds:     %2.2fms", GpuTimers.ms(CGpuTimers::Clouds));
            font.OutNext("- march:      %2.2fms", GpuTimers.ms(CGpuTimers::CloudsMarch));
            font.OutNext("- combine:    %2.2fms", GpuTimers.ms(CGpuTimers::Combine));
        }
        else
            font.OutNext("GPU frame:    n/a");
    }
    font.OutNext("Calc:         %2.2fms, %2.1f%%", BasicStats.Culling.result, PPP(BasicStats.Culling.result));
    font.OutNext("Skeletons:    %2.2fms, %d", BasicStats.Animation.result, BasicStats.Animation.count);
    font.OutNext("Primitives:   %2.2fms, %2.1f%%", BasicStats.Primitives.result, PPP(BasicStats.Primitives.result));
    font.OutNext("Wait-L:       %2.2fms, %2.1f%%", BasicStats.Wait.result, PPP(BasicStats.Wait.result));
    font.OutNext("Wait-S:       %2.2fms, %2.1f%%", BasicStats.WaitS.result, PPP(BasicStats.WaitS.result));
    font.OutNext("Skinning:     %2.2fms", BasicStats.Skinning.result);
    font.OutNext("DT_Vis/Cnt:   %2.2fms/%d", BasicStats.DetailVisibility.result, BasicStats.DetailCount);
    font.OutNext("DT_Render:    %2.2fms", BasicStats.DetailRender.result);
    font.OutNext("DT_Cache:     %2.2fms", BasicStats.DetailCache.result);
    font.OutNext("Wallmarks:    %2.2fms, %d/%d - %d", BasicStats.Wallmarks.result, BasicStats.StaticWMCount,
        BasicStats.DynamicWMCount, BasicStats.WMTriCount);
    font.OutNext("Glows:        %2.2fms", BasicStats.Glows.result);
    font.OutNext("Lights:       %2.2fms, %d", BasicStats.Lights.result, BasicStats.Lights.count);
    font.OutNext("RT:           %2.2fms, %d", BasicStats.RenderTargets.result, BasicStats.RenderTargets.count);
    font.OutNext("HUD:          %2.2fms", BasicStats.HUD.result);
    font.OutNext("P_calc:       %2.2fms", BasicStats.Projectors.result);
    font.OutNext("S_calc:       %2.2fms", BasicStats.ShadowsCalc.result);
    font.OutNext("S_render:     %2.2fms, %d", BasicStats.ShadowsRender.result, BasicStats.ShadowsRender.count);
    u32 occQs = BasicStats.OcclusionQueries ? BasicStats.OcclusionQueries : 1;
    font.OutNext("Occ-query:    %03.1f", 100.f * f32(BasicStats.OcclusionCulled) / occQs);
    font.OutNext("- queries:    %u", BasicStats.OcclusionQueries);
    font.OutNext("- culled:     %u", BasicStats.OcclusionCulled);
#undef PPP
    font.OutSkip();
    const auto& rcstats = combinedStats;
    font.OutNext("Vertices:     %d/%d", rcstats.render.verts, rcstats.render.calls ? rcstats.render.verts / rcstats.render.calls : 0);
    font.OutNext("Polygons:     %d/%d", rcstats.render.polys, rcstats.render.calls ? rcstats.render.polys / rcstats.render.calls : 0);
    font.OutNext("DIP/DP:       %d", rcstats.render.calls);
    font.OutNext("Compute:      %d", rcstats.compute.calls);
    font.OutNext("- Groups:     %d/%d/%d", rcstats.compute.groups_x, rcstats.compute.groups_y, rcstats.compute.groups_z);
    font.OutNext("S/T/M/C:      %d/%d/%d/%d", rcstats.states, rcstats.textures, rcstats.matrices, rcstats.constants);
    font.OutNext("RT/ZB/PP:     %d/%d/%d", rcstats.target_rt, rcstats.target_zb, rcstats.pp);
    font.OutNext("PS/VS/GS:     %d/%d/%d", rcstats.ps, rcstats.vs, rcstats.gs);
    font.OutNext("HS/DS/CS:     %d/%d/%d", rcstats.hs, rcstats.ds, rcstats.cs);
    font.OutNext("DECL/VB/IB:   %d/%d/%d", rcstats.decl, rcstats.vb, rcstats.ib);
    font.OutNext("XForms:       %d", rcstats.xforms);
    font.OutNext("Static:       %3.1f/%d", rcstats.r.s_static.verts / 1024.f, rcstats.r.s_static.dips);
    font.OutNext("Flora:        %3.1f/%d", rcstats.r.s_flora.verts / 1024.f, rcstats.r.s_flora.dips);
    font.OutNext("- lods:       %3.1f/%d", rcstats.r.s_flora_lods.verts / 1024.f, rcstats.r.s_flora_lods.dips);
    font.OutNext("Dynamic:      %3.1f/%d", rcstats.r.s_dynamic.verts / 1024.f, rcstats.r.s_dynamic.dips);
    font.OutNext("- sw:         %3.1f/%d", rcstats.r.s_dynamic_sw.verts / 1024.f, rcstats.r.s_dynamic_sw.dips);
    font.OutNext("- inst:       %3.1f/%d", rcstats.r.s_dynamic_inst.verts / 1024.f, rcstats.r.s_dynamic_inst.dips);
    font.OutNext("- 1B:         %3.1f/%d", rcstats.r.s_dynamic_1B.verts / 1024.f, rcstats.r.s_dynamic_1B.dips);
    font.OutNext("- 2B:         %3.1f/%d", rcstats.r.s_dynamic_2B.verts / 1024.f, rcstats.r.s_dynamic_2B.dips);
    font.OutNext("- 3B:         %3.1f/%d", rcstats.r.s_dynamic_3B.verts / 1024.f, rcstats.r.s_dynamic_3B.dips);
    font.OutNext("- 4B:         %3.1f/%d", rcstats.r.s_dynamic_4B.verts / 1024.f, rcstats.r.s_dynamic_4B.dips);
    font.OutNext("Details:      %3.1f/%d", rcstats.r.s_details.verts / 1024.f, rcstats.r.s_details.dips);
    if (alert)
    {
        if (rcstats.render.verts > 500000)
            alert->Print(font, "Verts     > 500k: %d", rcstats.render.verts);
        if (rcstats.render.calls > 1000)
            alert->Print(font, "DIP/DP    > 1k:   %d", rcstats.render.calls);
        if (BasicStats.DetailCount > 1000)
            alert->Print(font, "DT_count  > 1000: %u", BasicStats.DetailCount);
    }
    BasicStats.FrameStart();
}
} // namespace xray::render::RENDER_NAMESPACE
