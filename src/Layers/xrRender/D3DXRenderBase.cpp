#include "stdafx.h"

#include "D3DXRenderBase.h"
#include "D3DUtils.h"
#include "dxUIRender.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/PerformanceAlert.hpp"
#if defined(USE_DX11)
#include "Layers/xrRenderDX11/dx11GpuTimers.h"
#endif
#if RENDER == R_R4
#include "da_temporal.h"
#include "Layers/xrRenderPC_R4/da_streamline.h"
#include "Layers/xrRenderPC_R4/da_framegen.h"
#include "Layers/xrRenderPC_R4/da_offload.h"
#include "da_menu_frame.h"
#endif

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
#if RENDER == R_R4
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
#endif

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

void D3DXRenderBase::setGamma(float fGamma)
{
    m_Gamma.Gamma(fGamma);
}

void D3DXRenderBase::setBrightness(float fGamma)
{
    m_Gamma.Brightness(fGamma);
}

void D3DXRenderBase::setContrast(float fGamma)
{
    m_Gamma.Contrast(fGamma);
}

void D3DXRenderBase::updateGamma()
{
    m_Gamma.Update();
}

void D3DXRenderBase::OnDeviceDestroy(bool bKeepTextures)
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
#if RENDER == R_R4
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.OnDeviceDestroy();
    }
#else
    RCache.OnDeviceDestroy();
#endif

    // Quad
    QuadIB.Release();

    // streams
    Index.Destroy();
    Vertex.Destroy();
}

void D3DXRenderBase::Destroy()
{
    xr_delete(Resources);
    HW.DestroyDevice();
}

void D3DXRenderBase::Reset(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2)
{
    ZoneScoped;
#if defined(DEBUG) && defined(USE_DX11)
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

#if defined(DEBUG) && defined(USE_DX11)
    _SHOW_REF("*ref +CRenderDevice::ResetTotal: DeviceREF:", HW.pDevice);
#endif
}

void D3DXRenderBase::ObtainRequiredWindowFlags(u32& windowFlags)
{
    HW.SetPrimaryAttributes(windowFlags);
}

void D3DXRenderBase::SetupStates()
{
    HW.Caps.Update();
#if RENDER == R_R4
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.SetupStates();
    }
#else
    RCache.SetupStates();
#endif
}

void D3DXRenderBase::OnDeviceCreate(const char* shName)
{
    ZoneScoped;

    // Signal everyone - device created

    // streams
    Vertex.Create();
    Index.Create();

    CreateQuadIB();

#if RENDER == R_R4
    for (int id = 0; id < R__NUM_CONTEXTS; ++id)
    {
        contexts_pool[id].cmd_list.context_id = id;
        contexts_pool[id].cmd_list.OnDeviceCreate();
    }
#else
    RCache.OnDeviceCreate();
#endif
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

void D3DXRenderBase::Create(SDL_Window* hWnd, u32& dwWidth, u32& dwHeight, float& fWidth_2, float& fHeight_2)
{
    ZoneScoped;

#if defined(USE_RENDERDOC) && defined(USE_DX11)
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
}

void D3DXRenderBase::overdrawBegin()
{
    RCache.dbg_OverdrawBegin();
}

void D3DXRenderBase::overdrawEnd()
{
    RCache.dbg_OverdrawEnd();
}

void D3DXRenderBase::DeferredLoad(bool E)
{
    Resources->DeferredLoad(E);
}
void D3DXRenderBase::ResourcesDeferredUpload()
{
    Resources->DeferredUpload();
}
void D3DXRenderBase::ResourcesDeferredUnload()
{
    Resources->DeferredUnload();
}
void D3DXRenderBase::ResourcesGetMemoryUsage(u32& m_base, u32& c_base, u32& m_lmaps, u32& c_lmaps)
{
    if (Resources)
        Resources->_GetMemoryUsage(m_base, c_base, m_lmaps, c_lmaps);
}

void D3DXRenderBase::ResourcesStoreNecessaryTextures()
{
    Resources->StoreNecessaryTextures();
}
void D3DXRenderBase::ResourcesDumpMemoryUsage()
{
    Resources->_DumpMemoryUsage();
}
DeviceState D3DXRenderBase::GetDeviceState()
{
    return HW.GetDeviceState();
}

bool D3DXRenderBase::GetForceGPU_REF()
{
    return HW.Caps.bForceGPU_REF;
}
u32 D3DXRenderBase::GetCacheStatPolys()
{
#if RENDER == R_R4
    u32 polygons{};
    for (u32 id = 0; id < R__NUM_CONTEXTS; ++id)
        polygons += contexts_pool[id].cmd_list.stat.render.polys;
    return polygons;
#else
    return RCache.stat.render.polys;
#endif
}
void D3DXRenderBase::Begin()
{
    HW.BeginScene();
#if RENDER == R_R4
    for (u32 id = 0; id < R__NUM_PARALLEL_CONTEXTS; ++id)
        ZeroMemory(&contexts_pool[id].cmd_list.stat, sizeof(contexts_pool[id].cmd_list.stat));
    auto& immediate = get_imm_context().cmd_list;
    immediate.OnFrameBegin();
    immediate.set_CullMode(CULL_CW);
    immediate.set_CullMode(CULL_CCW);
#else
    RCache.OnFrameBegin();
    RCache.set_CullMode(CULL_CW);
    RCache.set_CullMode(CULL_CCW);
#endif
    Vertex.Flush();
    Index.Flush();
    if (HW.Caps.SceneMode)
        overdrawBegin();
}

void D3DXRenderBase::Clear()
{
    RCache.ClearZB(RCache.get_ZB(), 1.0f, 0);
    if (psDeviceFlags.test(rsClearBB))
    {
        RCache.ClearRT(RCache.get_RT(), {}); // black
    }
}

void D3DXRenderBase::End()
{
    if (HW.Caps.SceneMode)
        overdrawEnd();
 #if RENDER == R_R4
    get_imm_context().cmd_list.OnFrameEnd();
#else
    RCache.OnFrameEnd();
#endif

    // we're done with rendering
    cleanup_contexts();

#if RENDER == R_R4
    {
        dx11GpuTimerScope gpu_present_prep(dx11GpuTimers::PresentPrep);
        // the game's frame under the pause menu ($user$game_frame), as it is about to be shown
        da_menu_frame_capture();
        // A frame nothing prepared (menu, loading screen) is shown without a generated one.
        da_framegen_present();
    }
#endif
#if defined(USE_DX11)
    // The GPU timers' frame ends here when it logs its anatomy: the UI drawn after the render is in it.
    GpuTimers.FramePresent();
#endif
    HW.EndScene();
#if RENDER == R_R4
    OnFrameMarker(FrameMarker::PresentStart);
    HW.Present();
    OnFrameMarker(FrameMarker::PresentEnd);
#else
    HW.Present();
#endif
}

#if RENDER == R_R4
void D3DXRenderBase::OnFrameMarker(FrameMarker marker)
{
    da_offload_frame_marker(marker);
    da_streamline_frame_marker(marker);
}

// Once per frame, after the frame's work and before the engine's limiter.
bool D3DXRenderBase::OwnFrameLimit(u32 fpsLimit)
{
    da_offload_frame_done();
    return da_streamline_frame_limit(fpsLimit);
}
#endif

void D3DXRenderBase::ResourcesDestroyNecessaryTextures()
{
    Resources->DestroyNecessaryTextures();
    // The device calls this as a level's precache ends, behind the loading screen: what the precache created joins
    // the prewarm, and the pipelines built so far go to disk.
    HW.PrewarmPipelines();
    HW.SavePipelines();
}

void D3DXRenderBase::PrewarmPipelines() { HW.PrewarmPipelines(); }
void D3DXRenderBase::ClearTarget()
{
    RCache.ClearRT(RCache.get_RT(), {}); // black
}

void D3DXRenderBase::SetCacheXform(Fmatrix& mView, Fmatrix& mProject)
{
#if RENDER == R_R4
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
#else
    RCache.set_xform_view(mView);
    RCache.set_xform_project(mProject);
#endif
}

bool D3DXRenderBase::HWSupportsShaderYUV2RGB()
{
    u32 v_dev = CAP_VERSION(HW.Caps.raster_major, HW.Caps.raster_minor);
    u32 v_need = CAP_VERSION(2, 0);
    return v_dev >= v_need;
}

void D3DXRenderBase::OnAssetsChanged()
{
    ZoneScoped;
    Resources->m_textures_description.UnLoad();
    Resources->m_textures_description.Load();
}

xrImTextureData D3DXRenderBase::GetImGuiTextureId(pcstr texture_name)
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

void D3DXRenderBase::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    BasicStats.FrameEnd();
    auto renderTotal = Device.GetStats().RenderTotal.result;
#if RENDER == R_R4
    CBackend::_stats combinedStats{};
    for (u32 id = 0; id < R__NUM_CONTEXTS; ++id)
        accumulate_backend_stats(combinedStats, contexts_pool[id].cmd_list.stat);
#else
    const CBackend::_stats& combinedStats = RCache.stat;
#endif
#define PPP(a) (100.f * float(a) / renderTotal)
    font.OutNext("*** RENDER:   %2.2fms", renderTotal);
#if RENDER == R_R4 && defined(USE_DX11)
    // GPU pass timing (timestamp queries, ~3 frames old). "n/a" until the first readback or
    // while the GPU clock is disjoint.
    if (GpuTimers.enabled())
    {
        if (GpuTimers.valid())
        {
            font.OutNext("GPU frame:    %2.2fms", GpuTimers.ms(dx11GpuTimers::Frame));
            font.OutNext("- scene:      %2.2fms", GpuTimers.ms(dx11GpuTimers::Scene));
            font.OutNext("- sun:        %2.2fms", GpuTimers.ms(dx11GpuTimers::Sun));
            font.OutNext("- lights:     %2.2fms", GpuTimers.ms(dx11GpuTimers::Lights));
            font.OutNext("- clouds:     %2.2fms", GpuTimers.ms(dx11GpuTimers::Clouds));
            font.OutNext("- march:      %2.2fms", GpuTimers.ms(dx11GpuTimers::CloudsMarch));
            font.OutNext("- combine:    %2.2fms", GpuTimers.ms(dx11GpuTimers::Combine));
        }
        else
            font.OutNext("GPU frame:    n/a");
    }
#endif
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
