#include "stdafx.h"
#include "FluidManager.h"
#include "FluidBlenders.h"
#include "FluidData.h"
#include "FluidGrid.h"
#include "FluidRenderer.h"
#include "FluidObstacles.h"
#include "FluidEmitters.h"


namespace xray::render::RENDER_NAMESPACE
{
IReader* open_shader(pcstr shader);

namespace
{
// The compute kernels of the campfire's step, in the order of CFluidManager::ComputeKernel (PERF_DESIGN.md F2).
constexpr pcstr fluid_kernel_names[] = {"fluid_step_advect", "fluid_step_advect_dafire", "fluid_step_advect_vel_dafire",
    "fluid_step_vorticity", "fluid_step_confinement", "fluid_step_divergence_dafire", "fluid_step_jacobi",
    "fluid_step_project", "fluid_step_divergence_mask", "fluid_step_jacobi_fast", "fluid_step_jacobi_pair"};

// The volumes the compute step writes as storage images; the others are only read.
bool fluid_written_by_compute(size_t rtIndex)
{
    return rtIndex == CFluidManager::RENDER_TARGET_VELOCITY1 || rtIndex == CFluidManager::RENDER_TARGET_COLOR ||
        rtIndex == CFluidManager::RENDER_TARGET_TEMPSCALAR || rtIndex == CFluidManager::RENDER_TARGET_TEMPVECTOR ||
        rtIndex == CFluidManager::RENDER_TARGET_TEMPPRESSURE;
}
} // namespace

CFluidManager FluidManager;

LPCSTR CFluidManager::m_pEngineTextureNames[NUM_RENDER_TARGETS] = {
    "$user$Texture_velocity1", //RENDER_TARGET_VELOCITY1 = 0,
    // Swap with object's
    "$user$Texture_color_out", //RENDER_TARGET_COLOR,
    "$user$Texture_obstacles", //RENDER_TARGET_OBSTACLES,
    "$user$Texture_obstvelocity", //RENDER_TARGET_OBSTVELOCITY,
    "$user$Texture_tempscalar", //RENDER_TARGET_TEMPSCALAR,
    "$user$Texture_tempvector", // RENDER_TARGET_TEMPVECTOR,
    "$user$Texture_temppressure", // RENDER_TARGET_TEMPPRESSURE,
    // For textures generated from local data
    "$user$Texture_velocity0", //RENDER_TARGET_VELOCITY0 = NUM_OWN_RENDER_TARGETS,
    "$user$Texture_pressure", //RENDER_TARGET_PRESSURE,
    "$user$Texture_color", //RENDER_TARGET_COLOR_IN,
};

LPCSTR CFluidManager::m_pShaderTextureNames[NUM_RENDER_TARGETS] = {
    "Texture_velocity1", //RENDER_TARGET_VELOCITY1 = 0,
    // Swap with object's
    "Texture_color_out", //RENDER_TARGET_COLOR,
    "Texture_obstacles", //RENDER_TARGET_OBSTACLES,
    "Texture_obstvelocity", //RENDER_TARGET_OBSTVELOCITY,
    "Texture_tempscalar", //RENDER_TARGET_TEMPSCALAR,
    "Texture_tempvector", //RENDER_TARGET_TEMPVECTOR,
    "Texture_temppressure", // RENDER_TARGET_TEMPPRESSURE,
    // For textures generated from local data
    "Texture_velocity0", //RENDER_TARGET_VELOCITY0 = NUM_OWN_RENDER_TARGETS,
    "Texture_pressure", //  RENDER_TARGET_PRESSURE,
    "Texture_color", // RENDER_TARGET_COLOR_IN,
};

CFluidManager::CFluidManager()
    : m_bInited(false),
      // m_nIterations(10), m_bUseBFECC(true),
      m_nIterations(6), m_bUseBFECC(true),
      // m_nIterations(6), m_bUseBFECC(false),
      m_fSaturation(0.78f), m_bAddDensity(true), m_fImpulseSize(0.15f), m_fConfinementScale(0.0f), m_fDecay(1.0f),
      m_pGrid(nullptr), m_pRenderer(nullptr), m_pObstaclesHandler(nullptr)
{
    ZeroMemory(pRenderTargetViews, sizeof(pRenderTargetViews));

    // RenderTargetFormats [RENDER_TARGET_VELOCITY0] = gvk::FORMAT_R16G16B16A16_FLOAT;
    RenderTargetFormats[RENDER_TARGET_VELOCITY1] = gvk::FORMAT_R16G16B16A16_FLOAT;
    // RenderTargetFormats [RENDER_TARGET_PRESSURE] = gvk::FORMAT_R16_FLOAT;
    //	(temperature, fuel, burn, soot) for the campfire; the stock volumes use x alone.
    RenderTargetFormats[RENDER_TARGET_COLOR] = gvk::FORMAT_R16G16B16A16_FLOAT;
    RenderTargetFormats[RENDER_TARGET_OBSTACLES] = gvk::FORMAT_R8_UNORM;
    RenderTargetFormats[RENDER_TARGET_OBSTVELOCITY] = gvk::FORMAT_R16G16B16A16_FLOAT;
    // RENDER_TARGET_TEMPSCALAR: for AdvectBFECC and for Jacobi (for pressure projection)
    RenderTargetFormats[RENDER_TARGET_TEMPSCALAR] = gvk::FORMAT_R16G16B16A16_FLOAT;
    // RENDER_TARGET_TEMPVECTOR: for Advect2, Divergence, and Vorticity
    RenderTargetFormats[RENDER_TARGET_TEMPVECTOR] = gvk::FORMAT_R16G16B16A16_FLOAT;
    RenderTargetFormats[RENDER_TARGET_TEMPPRESSURE] = gvk::FORMAT_R16_FLOAT;
}

CFluidManager::~CFluidManager() { Destroy(); }
void CFluidManager::Initialize(int width, int height, int depth)
{
    // if (strstr(Core.Params,"-no_volumetric_fog"))
    if (!RImplementation.o.volumetricfog)
        return;

    Destroy();

    m_iTextureWidth = width;
    m_iTextureHeight = height;
    m_iTextureDepth = depth;
    m_bScratchZeroEdges = false;
    m_bObstVelocityZero = false;

    InitShaders();

    gvk::Texture3DDesc desc;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_RENDER_TARGET;
    desc.CPUAccessFlags = 0;
    desc.MipLevels = 1;
    desc.MiscFlags = 0;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.Width = width;
    desc.Height = height;
    desc.Depth = depth;

    gvk::ShaderResourceViewDesc SRVDesc;
    ZeroMemory(&SRVDesc, sizeof(SRVDesc));
    SRVDesc.ViewDimension = gvk::SRV_DIMENSION_TEXTURE3D;
    SRVDesc.Texture3D.MipLevels = 1;
    SRVDesc.Texture3D.MostDetailedMip = 0;

    for (size_t rtIndex = 0; rtIndex < NUM_RENDER_TARGETS; rtIndex++)
    {
        PrepareTexture(rtIndex);
        pRenderTargetViews[rtIndex] = nullptr;
    }

    for (size_t rtIndex = 0; rtIndex < NUM_OWN_RENDER_TARGETS; rtIndex++)
    {
        desc.Format = RenderTargetFormats[rtIndex];
        SRVDesc.Format = RenderTargetFormats[rtIndex];
        CreateRTTextureAndViews(rtIndex, desc);
    }

    Reset();

    m_pGrid = xr_new<CFluidGrid>();

    m_pGrid->Initialize(m_iTextureWidth, m_iTextureHeight, m_iTextureDepth);

    m_pRenderer = xr_new<CFluidRenderer>();
    m_pRenderer->Initialize(m_iTextureWidth, m_iTextureHeight, m_iTextureDepth);

    m_pObstaclesHandler = xr_new<CFluidObstacles>(m_iTextureWidth, m_iTextureHeight, m_iTextureDepth, m_pGrid);

    m_pEmittersHandler = xr_new<CFluidEmitters>(m_iTextureWidth, m_iTextureHeight, m_iTextureDepth, m_pGrid);

    m_bInited = true;

    //  Create and grid and renderer here
    // grid = new Grid( m_pD3DDevice );
    // renderer = new VolumeRenderer( m_pD3DDevice );
}

//  Give the named $user$ textures new surfaces after a level change, without touching
//  anything else.
//
//  A level change unloads every texture the resource manager holds, so the 3D surfaces behind
//  the fluid's own $user$ textures go with them: the simulation keeps stepping and the grid is
//  still voxelised - the log even says so - while the march reads and writes nowhere, and a
//  campfire renders as empty air.
//
//  Tearing the subsystem down and standing it up again fixed that and introduced something
//  worse. Destroy() drops the manager's references to those CTexture objects, and the compiled
//  fluid shaders hold pointers to exactly those objects in their pass texture lists; whether
//  the registry hands the same ones back, or evicts them first and builds new ones, depends on
//  when the deferred unload happens to run. About half of all level loads on some levels
//  crashed rebuilding the shaders against that.
//
//  So the identity of nothing changes here. The CTexture objects stay, the shaders stay, and
//  only the D3D surfaces and views underneath are made again.
void CFluidManager::RebindResources()
{
    if (!m_bInited)
        return;
    m_bScratchZeroEdges = false;
    m_bObstVelocityZero = false;

    for (size_t rtIndex = 0; rtIndex < NUM_RENDER_TARGETS; rtIndex++)
    {
        if (rtIndex == RENDER_TARGET_OBSTACLES)
            _RELEASE(m_pOwnObstacles);
        if (rtIndex == RENDER_TARGET_COLOR)
            m_pColorSurface = nullptr;
        _RELEASE(pRenderTargetViews[rtIndex]);
        _RELEASE(pUAViews[rtIndex]);
        //  Only if the subsystem never got one: an existing texture is deliberately kept.
        if (!pRTTextures[rtIndex])
            PrepareTexture(rtIndex);
    }

    gvk::Texture3DDesc desc;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_RENDER_TARGET;
    desc.CPUAccessFlags = 0;
    desc.MipLevels = 1;
    desc.MiscFlags = 0;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.Width = m_iTextureWidth;
    desc.Height = m_iTextureHeight;
    desc.Depth = m_iTextureDepth;

    for (size_t rtIndex = 0; rtIndex < NUM_OWN_RENDER_TARGETS; rtIndex++)
    {
        desc.Format = RenderTargetFormats[rtIndex];
        CreateRTTextureAndViews(rtIndex, desc);
    }

    Reset();

    if (m_pRenderer)
        m_pRenderer->RebindResources();
}

void CFluidManager::Destroy()
{
    if (!m_bInited)
        return;

    //  Destroy grid and renderer here
    xr_delete(m_pEmittersHandler);
    xr_delete(m_pObstaclesHandler);
    xr_delete(m_pRenderer);
    xr_delete(m_pGrid);
    // grid = new Grid( m_pD3DDevice );
    // renderer = new VolumeRenderer( m_pD3DDevice );

    // for(size_t rtIndex=0; rtIndex<NUM_OWN_RENDER_TARGETS; rtIndex++)
    for (size_t rtIndex = 0; rtIndex < NUM_RENDER_TARGETS; rtIndex++)
        DestroyRTTextureAndViews(rtIndex);

    DestroyShaders();

    m_bInited = false;
}

void CFluidManager::InitShaders()
{
    {
        CBlender_fluid_advect Blender;
        ref_shader shader;
        shader.create(&Blender, "null");
        for (size_t i = 0; i < 4; ++i)
            m_SimulationTechnique[SS_Advect + i] = shader->E[i];
    }

    {
        CBlender_fluid_advect_velocity Blender;
        ref_shader shader;
        shader.create(&Blender, "null");
        for (size_t i = 0; i < 2; ++i)
            m_SimulationTechnique[SS_AdvectVel + i] = shader->E[i];
    }

    {
        CBlender_fluid_simulate Blender;
        ref_shader shader;
        shader.create(&Blender, "null");
        for (size_t i = 0; i < 5; ++i)
            m_SimulationTechnique[SS_Vorticity + i] = shader->E[i];
    }

    {
        CBlender_fluid_dafire Blender;
        ref_shader shader;
        shader.create(&Blender, "null");
        for (size_t i = 0; i < 3; ++i)
            m_SimulationTechnique[SS_DaFireAdvect + i] = shader->E[i];
    }

    //  The step as compute: every kernel or none, so a missing file keeps the draw path.
    const auto there = [](size_t first, size_t last) {
        bool present = true;
        for (size_t i = first; i < last; ++i)
        {
            string_path file;
            xr_sprintf(file, "%s.cs", fluid_kernel_names[i]);
            IReader* reader = open_shader(file);
            present = present && reader;
            FS.r_close(reader);
        }
        return present;
    };
    static_assert(std::size(fluid_kernel_names) == CK_Total);
    if (there(0, CK_Num))
    {
        //  The paired iterations read what the mask kernel writes: they come only with the pressure's own pair.
        const size_t count = !there(CK_Num, CK_JacobiPair) ? CK_Num : (there(CK_JacobiPair, CK_Total) ? CK_Total : CK_JacobiPair);
        for (size_t i = 0; i < count; ++i)
        {
            CBlender_fluid_compute Blender(fluid_kernel_names[i]);
            m_ComputeKernel[i].create(&Blender, "null");
        }
    }
    else
        Msg("! [fluid] the compute kernels are missing: the simulation keeps its draws");
}

void CFluidManager::DestroyShaders()
{
    for (size_t i = 0; i < SS_NumShaders; ++i)
    {
        //  Release shader's element.
        m_SimulationTechnique[i] = nullptr;
    }
    for (ref_shader& kernel : m_ComputeKernel)
        kernel = nullptr;
}

void CFluidManager::PrepareTexture(size_t rtIndex)
{
    pRTTextures[rtIndex] = RImplementation.Resources->_CreateTexture(m_pEngineTextureNames[rtIndex]);
}

void CFluidManager::CreateRTTextureAndViews(size_t rtIndex, gvk::Texture3DDesc TexDesc)
{
    // Resources must be already released by Destroy().

    gvk::Texture3D* pRT;

    // The compute step writes these volumes as storage images (PERF_DESIGN.md F2).
    const bool storage = fluid_written_by_compute(rtIndex);
    if (storage)
        TexDesc.BindFlags |= gvk::BIND_UNORDERED_ACCESS;

    // Create the texture
    CHK_DX(HW.pDevice->CreateTexture3D(&TexDesc, nullptr, &pRT));
    // Create the render target view
    gvk::RenderTargetViewDesc DescRT;
    DescRT.Format = TexDesc.Format;
    DescRT.ViewDimension = gvk::RTV_DIMENSION_TEXTURE3D;
    DescRT.Texture3D.FirstWSlice = 0;
    DescRT.Texture3D.MipSlice = 0;
    DescRT.Texture3D.WSize = TexDesc.Depth;

    CHK_DX(HW.pDevice->CreateRenderTargetView(pRT, &DescRT, &pRenderTargetViews[rtIndex]));
    // Without the view the step keeps its draws (ComputeReady).
    if (storage && FAILED(HW.pDevice->CreateUnorderedAccessView(pRT, nullptr, &pUAViews[rtIndex])))
        pUAViews[rtIndex] = nullptr;

    pRTTextures[rtIndex]->surface_set(pRT);

    if (rtIndex == RENDER_TARGET_OBSTACLES)
    {
        _RELEASE(m_pOwnObstacles);
        m_pOwnObstacles = pRT;
        m_pOwnObstacles->AddRef();
    }
    if (rtIndex == RENDER_TARGET_COLOR)
        m_pColorSurface = pRT;

    // CTexture owns gvk::Texture3D interface
    pRT->Release();
}
void CFluidManager::DestroyRTTextureAndViews(size_t rtIndex)
{
    if (rtIndex == RENDER_TARGET_OBSTACLES)
        _RELEASE(m_pOwnObstacles);
    if (rtIndex == RENDER_TARGET_COLOR)
        m_pColorSurface = nullptr;
    // pRTTextures[rtIndex]->surface_set(0);
    pRTTextures[rtIndex] = nullptr;
    _RELEASE(pRenderTargetViews[rtIndex]);
    _RELEASE(pUAViews[rtIndex]);
}

void CFluidManager::Reset()
{
    for (size_t rtIndex = 0; rtIndex < NUM_OWN_RENDER_TARGETS; rtIndex++)
    {
        RCache.ClearRT(pRenderTargetViews[rtIndex], {}); // black
    }
}

void CFluidManager::Update(CFluidData& FluidData, float timestep)
{
    PIX_EVENT(simulate_fluid);

    const CFluidData::Settings& VolumeSettings = FluidData.GetSettings();
    const bool bSimulateFire = (VolumeSettings.m_SimulationType == CFluidData::ST_FIRE);
    const bool bDaFire = (VolumeSettings.m_SimulationType == CFluidData::ST_DA_FIRE);

    AttachFluidData(FluidData);

    // All drawing will take place to a viewport with the dimensions of a 3D texture slice
    RenderViewport rtViewport;
    rtViewport.TopLeftX = 0;
    rtViewport.TopLeftY = 0;
    rtViewport.Width = (float)m_iTextureWidth;
    rtViewport.Height = (float)m_iTextureHeight;
    rtViewport.MinDepth = 0.0f;
    rtViewport.MaxDepth = 1.0f;
    RCache.SetViewport(rtViewport);

    RCache.set_ZB(nullptr);

    /*
    // Update the obstacle velocity based on its movement
    {
        obstVelocity = (obstPos - obstPrevPos) / timestep;
        // Exagerate the velocity a bit to give more momentum to the smoke
        obstVelocity *= 1.5f;
        // Scale obstVelocity to voxel space
        obstVelocity.x *= grid->dim[0]; obstVelocity.y *= grid->dim[1]; obstVelocity.z *= grid->dim[2];
        pEffect->GetVariableByName("obstVelocity")->AsVector()->SetFloatVector(obstVelocity);
        obstPrevPos = obstPos;
    }

    // Hard-coded procedural obstacle box for simple testing
    if( mustUpdateObstacles ) {
        UpdateObstacles();
        mustUpdateObstacles = true;
    }
    */

    //	The campfire's obstacles are the level itself: the effect voxelised the wood, the
    //	ground and whatever else stands in the box once, so nothing is rasterised per frame.
    //	The manager's own obstacle texture is put back before we leave.
    bool bObstaclesLent = false;
    if (bDaFire)
    {
        if (gvk::Texture3D* pStatic = FluidData.GetStaticObstacles())
        {
            pRTTextures[RENDER_TARGET_OBSTACLES]->surface_set(pStatic);
            bObstaclesLent = true;
        }
        if (!m_bObstVelocityZero)
            RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_OBSTVELOCITY], {});
        m_bObstVelocityZero = true;
    }
    else
    {
        UpdateObstacles(FluidData, timestep);
        m_bObstVelocityZero = false;
    }

    // Set vorticity confinment and decay parameters
    if (m_bUseBFECC)
    {
        if (bSimulateFire)
        {
            m_fConfinementScale = 0.03f;
            m_fDecay = 0.9995f;
        }
        else
        {
            m_fConfinementScale = 0.06f;
            m_fDecay = 0.994f;
        }
    }
    else
    {
        m_fConfinementScale = 0.12f;
        m_fDecay = 0.9995f;
    }

    m_fConfinementScale = VolumeSettings.m_fConfinementScale;
    m_fDecay = VolumeSettings.m_fDecay;

    if (bDaFire)
    {
        const CFluidData::DaFireParams& fire = VolumeSettings.m_DaFire;

        if (ComputeReady())
            SimulateDaFireCompute(timestep, fire);
        else
        {
            m_bScratchZeroEdges = false;
            AdvectDaFire(timestep, fire);
            AdvectVelocityDaFire(timestep, fire);
            ApplyVorticityConfinement(timestep);
            ComputeVelocityDivergenceDaFire(fire);
            ComputePressure(timestep, fire.m_iIterations);
            ProjectVelocity(timestep);
        }
    }
    else
    {
        m_bScratchZeroEdges = false;
        if (m_bUseBFECC)
            AdvectColorBFECC(timestep, bSimulateFire);
        else
            AdvectColor(timestep, bSimulateFire);

        AdvectVelocity(timestep, VolumeSettings.m_fGravityBuoyancy);

        ApplyVorticityConfinement(timestep);

        ApplyExternalForces(FluidData, timestep);

        ComputeVelocityDivergence(timestep);

        ComputePressure(timestep, m_nIterations);

        ProjectVelocity(timestep);
    }

    DetachAndSwapFluidData(FluidData);

    if (bObstaclesLent)
        pRTTextures[RENDER_TARGET_OBSTACLES]->surface_set(m_pOwnObstacles);

    //  Restore render state
    CRenderTarget* pTarget = RImplementation.Target;
    pTarget->u_setrt(RCache, pTarget->rt_Generic_0_r, nullptr, nullptr, pTarget->rt_MSAADepth->pZRT[RCache.context_id]); // LDR RT

    RImplementation.rmNormal(RCache);
    // RImplementation.Target->phase_scene_begin();
}

void CFluidManager::AttachFluidData(CFluidData& FluidData)
{
    PIX_EVENT(AttachFluidData);

    for (size_t i = 0; i < CFluidData::VP_NUM_TARGETS; ++i)
    {
        gvk::Texture3D* pT = FluidData.GetTexture((CFluidData::eVolumePrivateRT)i);
        pRTTextures[RENDER_TARGET_VELOCITY0 + i]->surface_set(pT);
        _RELEASE(pT);

        VERIFY(!pRenderTargetViews[RENDER_TARGET_VELOCITY0 + i]);
        pRenderTargetViews[RENDER_TARGET_VELOCITY0 + i] = FluidData.GetView((CFluidData::eVolumePrivateRT)i);
        _RELEASE(pUAViews[RENDER_TARGET_VELOCITY0 + i]);
        pUAViews[RENDER_TARGET_VELOCITY0 + i] = FluidData.GetUAV((CFluidData::eVolumePrivateRT)i);
    }
}

void CFluidManager::DetachAndSwapFluidData(CFluidData& FluidData)
{
    PIX_EVENT(DetachAndSwapFluidData);

    gvk::Texture3D* pTTarg = m_pColorSurface;
    gvk::Texture3D* pTSrc = FluidData.GetTexture(CFluidData::VP_COLOR);
    if (!pTTarg || !pTSrc)
    {
        //  A volume built against a renderer that has since been torn down and made again.
        //  Nothing to swap; let it go rather than take the frame down with it.
        _RELEASE(pTSrc);
        return;
    }
    FluidData.SetTexture(CFluidData::VP_COLOR, pTTarg);
    pRTTextures[RENDER_TARGET_COLOR]->surface_set(pTSrc);
    m_pColorSurface = pTSrc;
    _RELEASE(pTSrc);

    gvk::RenderTargetView* pV = FluidData.GetView(CFluidData::VP_COLOR);
    FluidData.SetView(CFluidData::VP_COLOR, pRenderTargetViews[RENDER_TARGET_COLOR]);
    _RELEASE(pRenderTargetViews[RENDER_TARGET_COLOR]);
    pRenderTargetViews[RENDER_TARGET_COLOR] = pV;

    //  The storage views follow the colour textures through the swap.
    gvk::UnorderedAccessView* pU = FluidData.GetUAV(CFluidData::VP_COLOR);
    FluidData.SetUAV(CFluidData::VP_COLOR, pUAViews[RENDER_TARGET_COLOR]);
    _RELEASE(pUAViews[RENDER_TARGET_COLOR]);
    pUAViews[RENDER_TARGET_COLOR] = pU;

    for (size_t i = 0; i < CFluidData::VP_NUM_TARGETS; ++i)
    {
        pRTTextures[RENDER_TARGET_VELOCITY0 + i]->surface_set(nullptr);
        _RELEASE(pRenderTargetViews[RENDER_TARGET_VELOCITY0 + i]);
        _RELEASE(pUAViews[RENDER_TARGET_VELOCITY0 + i]);
    }
}

void CFluidManager::AdvectColorBFECC(float timestep, bool bTeperature)
{
    static shared_str strModulate("modulate");
    static shared_str strTimeStep("timestep");
    static shared_str strForward("forward");
    static shared_str strHalfVolumeDim("halfVolumeDim");

    PIX_EVENT(AdvectColorBFECC);

    // Clear to zero
    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR]);
    RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR], {});
    if (bTeperature)
        RCache.set_Element(m_SimulationTechnique[SS_AdvectTemp]);
    else
        RCache.set_Element(m_SimulationTechnique[SS_Advect]);
    // Advect forward to get \phi^(n+1)
    // pShaderResourceVariables[RENDER_TARGET_TEMPVECTOR]->SetResource( NULL );
    // TimeStepShaderVariable->SetFloat(timestep);
    RCache.set_c(strTimeStep, timestep);
    // ModulateShaderVariable->SetFloat(1.0f);
    RCache.set_c(strModulate, 1.0f);
    // ForwardShaderVariable->SetFloat(1.0f);
    RCache.set_c(strForward, 1.0f);
    // SetRenderTarget( RENDER_TARGET_TEMPVECTOR );
    // TechniqueAdvect->GetPassByIndex(0)->Apply(0);
    m_pGrid->DrawSlices();
    // m_pD3DDevice->OMSetRenderTargets(0, NULL, NULL);
    // pShaderResourceVariables[RENDER_TARGET_TEMPVECTOR]->SetResource(
    // pRenderTargetShaderViews[RENDER_TARGET_TEMPVECTOR] );

    // Advect back to get \bar{\phi}
    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_TEMPSCALAR]);
    RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPSCALAR], {});
    ref_selement AdvectElement;
    if (bTeperature)
        AdvectElement = m_SimulationTechnique[SS_AdvectTemp];
    else
        AdvectElement = m_SimulationTechnique[SS_Advect];

    RCache.set_Element(AdvectElement);
    // pShaderResourceVariables[RENDER_TARGET_TEMPSCALAR]->SetResource( NULL );
    // pShaderResourceVariables[RENDER_TARGET_COLOR0]->SetResource( pRenderTargetShaderViews[RENDER_TARGET_TEMPVECTOR]
    // );
    //  Overwrite RENDER_TARGET_COLOR0 with RENDER_TARGET_TEMPVECTOR
    //  Find texture index and patch texture manually using DirecX call!
    static shared_str strColorName(m_pEngineTextureNames[RENDER_TARGET_COLOR_IN]);
    STextureList* _T = &*(AdvectElement->passes[0]->T);
    u32 dwTextureStage = _T->find_texture_stage(strColorName);
    //  This will be overritten by the next technique.
    //  Otherwise we had to reset current texture list manually.
    pRTTextures[RENDER_TARGET_TEMPVECTOR]->bind(RCache, dwTextureStage);

    // TimeStepShaderVariable->SetFloat(timestep);
    RCache.set_c(strTimeStep, timestep);
    // ModulateShaderVariable->SetFloat(1.0f);
    RCache.set_c(strModulate, 1.0f);
    // ForwardShaderVariable->SetFloat(-1.0);
    RCache.set_c(strForward, -1.0f);
    // SetRenderTarget( RENDER_TARGET_TEMPSCALAR );
    // TechniqueAdvect->GetPassByIndex(0)->Apply(0);
    m_pGrid->DrawSlices();
    // m_pD3DDevice->OMSetRenderTargets(0, NULL, NULL);
    // pShaderResourceVariables[RENDER_TARGET_TEMPSCALAR]->SetResource(
    // pRenderTargetShaderViews[RENDER_TARGET_TEMPSCALAR] );

    // Advect forward but use the BFECC advection shader which
    //  uses both \phi and \bar{\phi} as source quantity
    //  (specifically, (3/2)\phi^n - (1/2)\bar{\phi})
    // if(ColorTextureNumber == 0)
    //{
    //  pShaderResourceVariables[RENDER_TARGET_COLOR1]->SetResource( pRenderTargetShaderViews[RENDER_TARGET_COLOR1] );
    //  SetRenderTarget( RENDER_TARGET_COLOR0 );
    //}
    // else
    //{
    //  pShaderResourceVariables[RENDER_TARGET_COLOR0]->SetResource( pRenderTargetShaderViews[RENDER_TARGET_COLOR0] );
    //  SetRenderTarget( RENDER_TARGET_COLOR1 );
    //}
    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_COLOR]);
    if (bTeperature)
        RCache.set_Element(m_SimulationTechnique[SS_AdvectBFECCTemp]);
    else
        RCache.set_Element(m_SimulationTechnique[SS_AdvectBFECC]);

    // HalfVolumeDimShaderVariable->SetFloatVector( (float*)&halfVol);
    Fvector4 halfVol;
    halfVol.set((float)m_iTextureWidth / 2.0f, (float)m_iTextureHeight / 2.0f, (float)m_iTextureDepth / 2.0f, 0.0f);
    RCache.set_c(strHalfVolumeDim, halfVol);
    // ModulateShaderVariable->SetFloat(decay);
    RCache.set_c(strModulate, m_fDecay);
    // ForwardShaderVariable->SetFloat(1.0);
    RCache.set_c(strForward, 1.0f);
    // TechniqueAdvectBFECC->GetPassByIndex(0)->Apply(0);
    m_pGrid->DrawSlices();
    // m_pD3DDevice->OMSetRenderTargets(0, NULL, NULL);
    // pShaderResourceVariables[RENDER_TARGET_TEMPSCALAR]->SetResource( NULL );
    // Apply the technique again so that the RENDER_TARGET_TEMPSCALAR shader resource is unbound
    // TechniqueAdvectBFECC->GetPassByIndex(0)->Apply(0);*/
}

void CFluidManager::AdvectColor(float timestep, bool bTeperature)
{
    static shared_str strModulate("modulate");
    static shared_str strTimeStep("timestep");
    static shared_str strForward("forward");

    PIX_EVENT(AdvectColor);
    // if(ColorTextureNumber == 0)
    //{
    //  pShaderResourceVariables[RENDER_TARGET_COLOR1]->SetResource( pRenderTargetShaderViews[RENDER_TARGET_COLOR1] );
    //  SetRenderTarget( RENDER_TARGET_COLOR0 );
    //}
    // else
    //{
    //  pShaderResourceVariables[RENDER_TARGET_COLOR0]->SetResource( pRenderTargetShaderViews[RENDER_TARGET_COLOR0] );
    //  SetRenderTarget( RENDER_TARGET_COLOR1 );
    //}

    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_COLOR]);

    if (bTeperature)
        RCache.set_Element(m_SimulationTechnique[SS_AdvectTemp]);
    else
        RCache.set_Element(m_SimulationTechnique[SS_Advect]);

    // TimeStepShaderVariable->SetFloat(timestep);
    RCache.set_c(strTimeStep, timestep);
    // ModulateShaderVariable->SetFloat(1.0f);
    RCache.set_c(strModulate, 1.0f);
    // ForwardShaderVariable->SetFloat(1.0);
    RCache.set_c(strForward, 1.0f);
    // ModulateShaderVariable->SetFloat(decay);
    RCache.set_c(strModulate, m_fDecay);
    // TechniqueAdvect->GetPassByIndex(0)->Apply(0);

    m_pGrid->DrawSlices();
}

void CFluidManager::AdvectVelocity(float timestep, float fGravity)
{
    static shared_str strModulate("modulate");
    static shared_str strTimeStep("timestep");
    static shared_str strForward("forward");
    static shared_str strGravityBuoyancy("GravityBuoyancy");

    PIX_EVENT(AdvectVelocity);

    // pShaderResourceVariables[RENDER_TARGET_VELOCITY1]->SetResource( NULL );
    // SetRenderTarget(RENDER_TARGET_VELOCITY1);
    // Advect velocity by the fluid velocity
    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_VELOCITY1]);

    if (_abs(fGravity) < 0.000001)
        RCache.set_Element(m_SimulationTechnique[SS_AdvectVel]);
    else
    {
        RCache.set_Element(m_SimulationTechnique[SS_AdvectVelGravity]);
        RCache.set_c(strGravityBuoyancy, fGravity);
    }

    // TimeStepShaderVariable->SetFloat(timestep);
    RCache.set_c(strTimeStep, timestep);
    // ModulateShaderVariable->SetFloat(1.0 );
    RCache.set_c(strModulate, 1.0f);
    // ForwardShaderVariable->SetFloat(1.0);
    RCache.set_c(strForward, 1.0f);
    // TechniqueAdvectVel->GetPassByIndex(0)->Apply(0);
    m_pGrid->DrawSlices();
    // m_pD3DDevice->OMSetRenderTargets(0, NULL, NULL);
    // pShaderResourceVariables[RENDER_TARGET_VELOCITY1]->SetResource( pRenderTargetShaderViews[RENDER_TARGET_VELOCITY1]
    // );
}

void CFluidManager::ApplyVorticityConfinement(float timestep)
{
    static shared_str strEpsilon("epsilon");
    static shared_str strTimeStep("timestep");

    PIX_EVENT(ApplyVorticityConfinement);

    // Compute vorticity
    // pShaderResourceVariables[RENDER_TARGET_TEMPVECTOR]->SetResource( NULL );
    // SetRenderTarget( RENDER_TARGET_TEMPVECTOR );
    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR]);
    RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR], {}); // black
    // TechniqueVorticity->GetPassByIndex(0)->Apply(0);
    RCache.set_Element(m_SimulationTechnique[SS_Vorticity]);
    m_pGrid->DrawSlices();
    // m_pD3DDevice->OMSetRenderTargets(0, NULL, NULL);
    // pShaderResourceVariables[RENDER_TARGET_TEMPVECTOR]->SetResource(
    // pRenderTargetShaderViews[RENDER_TARGET_TEMPVECTOR] );

    // Compute and apply vorticity confinement force
    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_VELOCITY1]);
    RCache.set_Element(m_SimulationTechnique[SS_Confinement]);
    // pShaderResourceVariables[RENDER_TARGET_VELOCITY1]->SetResource( NULL );
    // EpsilonShaderVariable->SetFloat(confinementScale);
    RCache.set_c(strEpsilon, m_fConfinementScale);
    // TimeStepShaderVariable->SetFloat(timestep);
    RCache.set_c(strTimeStep, timestep);
    // TechniqueConfinement->GetPassByIndex(0)->Apply(0);
    // SetRenderTarget( RENDER_TARGET_VELOCITY1 );
    // Add the confinement force to the rest of the forces
    m_pGrid->DrawSlices();
    // m_pD3DDevice->OMSetRenderTargets(0, NULL, NULL);
    // pShaderResourceVariables[RENDER_TARGET_VELOCITY1]->SetResource( pRenderTargetShaderViews[RENDER_TARGET_VELOCITY1]
    // );
}

void CFluidManager::ApplyExternalForces(const CFluidData& FluidData, float /*timestep*/)
{
    PIX_EVENT(ApplyExternalForces);

    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_COLOR]);
    m_pEmittersHandler->RenderDensity(FluidData);

    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_VELOCITY1]);
    m_pEmittersHandler->RenderVelocity(FluidData);
}

void CFluidManager::ComputeVelocityDivergence(float /*timestep*/)
{
    PIX_EVENT(ComputeVelocityDivergence);

    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR]);
    RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR], {}); // black
    RCache.set_Element(m_SimulationTechnique[SS_Divergence]);

    // pShaderResourceVariables[RENDER_TARGET_TEMPVECTOR]->SetResource( NULL );
    // SetRenderTarget( RENDER_TARGET_TEMPVECTOR );
    // TechniqueDivergence->GetPassByIndex(0)->Apply(0);
    m_pGrid->DrawSlices();
    // m_pD3DDevice->OMSetRenderTargets(0, NULL, NULL);
    // pShaderResourceVariables[RENDER_TARGET_TEMPVECTOR]->SetResource(
    // pRenderTargetShaderViews[RENDER_TARGET_TEMPVECTOR] );
}

void CFluidManager::ComputePressure(float /*timestep*/, int iterations)
{
    PIX_EVENT(ComputePressure);

    RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPSCALAR], {}); // black

    // gvk::Texture3D  *pTemp = (gvk::Texture3D*) pRTTextures[RENDER_TARGET_TEMPSCALAR]->surface_get();
    // gvk::Texture3D  *pPressure = (gvk::Texture3D*) pRTTextures[RENDER_TARGET_PRESSURE]->surface_get();

    // unbind this variable from the other technique that may have used it
    // pShaderResourceVariables[RENDER_TARGET_TEMPSCALAR]->SetResource( NULL );
    // TechniqueAdvectBFECC->GetPassByIndex(0)->Apply(0);
    RCache.set_RT(nullptr);
    ref_selement CurrentTechnique = m_SimulationTechnique[SS_Jacobi];
    RCache.set_Element(CurrentTechnique);

    //  Find texture index and patch texture manually using DirecX call!
    static shared_str strPressureName(m_pEngineTextureNames[RENDER_TARGET_PRESSURE]);
    STextureList* _T = &*(CurrentTechnique->passes[0]->T);
    u32 dwTextureStage = _T->find_texture_stage(strPressureName);
    // VERIFY(dwTextureStage != 1);
    /*
    u32                 dwTextureStage  = 0;
    STextureList*       _T = &*(CurrentTechnique->passes[0]->T);

    STextureList::iterator  _it     = _T->begin ();
    STextureList::iterator  _end    = _T->end   ();
    for (; _it!=_end; _it++)
    {
        std::pair<u32,ref_texture>&     loader  =   *_it;

        //  Shadowmap texture always uses 0 texture unit
        if (loader.second->cName==strPressureName)
        {
            //  Assign correct texture
            dwTextureStage  = loader.first;
            break;
        }
    }

    VERIFY(_it!=_end);
    */

    for (int iteration = 0; iteration < iterations / 2; iteration++)
    {
        // pShaderResourceVariables[RENDER_TARGET_PRESSURE]->SetResource(
        // pRenderTargetShaderViews[RENDER_TARGET_PRESSURE] );
        // TechniqueJacobi->GetPassByIndex(0)->Apply(0);
        // SetRenderTarget( RENDER_TARGET_TEMPSCALAR );
        RCache.set_RT(pRenderTargetViews[RENDER_TARGET_TEMPSCALAR]);
        pRTTextures[RENDER_TARGET_PRESSURE]->bind(RCache, dwTextureStage);
        m_pGrid->DrawSlices();
        // m_pD3DDevice->OMSetRenderTargets(0, NULL, NULL);
        // RCache.set_RT(0);

        // pShaderResourceVariables[RENDER_TARGET_PRESSURE]->SetResource(
        // pRenderTargetShaderViews[RENDER_TARGET_TEMPSCALAR] );
        // TechniqueJacobi->GetPassByIndex(0)->Apply(0);
        // SetRenderTarget( RENDER_TARGET_PRESSURE );
        RCache.set_RT(pRenderTargetViews[RENDER_TARGET_PRESSURE]);
        pRTTextures[RENDER_TARGET_TEMPSCALAR]->bind(RCache, dwTextureStage);
        m_pGrid->DrawSlices();
        // m_pD3DDevice->OMSetRenderTargets(0, NULL, NULL);
        // RCache.set_RT(0);
    }

    // pShaderResourceVariables[RENDER_TARGET_PRESSURE]->SetResource( pRenderTargetShaderViews[RENDER_TARGET_PRESSURE]
    // );
    // TechniqueJacobi->GetPassByIndex(0)->Apply(0);
}

void CFluidManager::ProjectVelocity(float /*timestep*/)
{
    static shared_str strModulate("modulate");

    PIX_EVENT(ProjectVelocity);

    // pShaderResourceVariables[RENDER_TARGET_VELOCITY0]->SetResource( NULL );
    // SetRenderTarget( RENDER_TARGET_VELOCITY0 );
    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_VELOCITY0]);
    RCache.set_Element(m_SimulationTechnique[SS_Project]);
    // ModulateShaderVariable->SetFloat(1.0f);
    RCache.set_c(strModulate, 1.0f);
    // TechniqueProject->GetPassByIndex(0)->Apply(0);
    m_pGrid->DrawSlices();
    // m_pD3DDevice->OMSetRenderTargets(0, NULL, NULL);
    // pShaderResourceVariables[RENDER_TARGET_VELOCITY0]->SetResource( pRenderTargetShaderViews[RENDER_TARGET_VELOCITY0]
    // );
}

void CFluidManager::SetDaFireConstants(const CFluidData::DaFireParams& p) const
{
    static shared_str strSrc("da_ff_src");
    static shared_str strBurn("da_ff_burn");
    static shared_str strBurn2("da_ff_burn2");
    static shared_str strWind("da_ff_wind");
    static shared_str strMisc("da_ff_misc");
    static shared_str strMisc2("da_ff_misc2");
    static shared_str strBlast("da_ff_blast");
    static shared_str strMisc3("da_ff_misc3");
    static shared_str strMisc4("da_ff_misc4");
    static shared_str strMisc5("da_ff_misc5");

    RCache.set_c(strSrc, p.m_vSource.x, p.m_vSource.y, p.m_vSource.z, p.m_fRadius);
    RCache.set_c(strBurn, p.m_fIgnition, p.m_fBurnPerT, p.m_fTPerBurn, p.m_fCooling);
    RCache.set_c(strBurn2, p.m_fFuelPerBurn, p.m_fSmokePerBurn, p.m_fExpansion, p.m_fFuelTarget);
    RCache.set_c(strWind, p.m_vWind.x, p.m_vWind.y, p.m_vWind.z, p.m_fWindRelax);
    RCache.set_c(strMisc, p.m_fBuoyancy, p.m_fInject, p.m_fTime, p.m_fBedRange);
    RCache.set_c(strMisc2, p.m_fSmokeFade, p.m_fVelDamp, p.m_fCouple, p.m_fPuff);
    RCache.set_c(strBlast, p.m_fBlastInject, p.m_fBlastRadius, p.m_fBlastSpeed, p.m_fBlastPilot);
    RCache.set_c(strMisc3, p.m_fSmokeLift, p.m_fGroundJet, p.m_fGroundDust, p.m_fRingEnv);
    RCache.set_c(strMisc4, p.m_fBlastDiv, p.m_fWindFloor, p.m_fDrainBand, p.m_fDrainRate);
    RCache.set_c(strMisc5, p.m_fSmoulder, p.m_fSpeedLimit, p.m_fBurnScale, 0.f);
}

//	The field step. The first two passes are the plain semi-Lagrangian round trip the
//	MacCormack correction needs; the third one advects, feeds the surface's fuel in and burns.
void CFluidManager::AdvectDaFire(float timestep, const CFluidData::DaFireParams& p)
{
    static shared_str strModulate("modulate");
    static shared_str strTimeStep("timestep");
    static shared_str strForward("forward");

    PIX_EVENT(AdvectDaFire);

    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR]);
    RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR], {});
    RCache.set_Element(m_SimulationTechnique[SS_Advect]);
    RCache.set_c(strTimeStep, timestep);
    RCache.set_c(strModulate, 1.0f);
    RCache.set_c(strForward, 1.0f);
    m_pGrid->DrawSlices();

    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_TEMPSCALAR]);
    RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPSCALAR], {});
    ref_selement AdvectElement = m_SimulationTechnique[SS_Advect];
    RCache.set_Element(AdvectElement);
    {
        //  Feed the forward result back in as the source of the backward pass.
        static shared_str strColorName(m_pEngineTextureNames[RENDER_TARGET_COLOR_IN]);
        STextureList* _T = &*(AdvectElement->passes[0]->T);
        const u32 dwTextureStage = _T->find_texture_stage(strColorName);
        pRTTextures[RENDER_TARGET_TEMPVECTOR]->bind(RCache, dwTextureStage);
    }
    RCache.set_c(strTimeStep, timestep);
    RCache.set_c(strModulate, 1.0f);
    RCache.set_c(strForward, -1.0f);
    m_pGrid->DrawSlices();

    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_COLOR]);
    RCache.set_Element(m_SimulationTechnique[SS_DaFireAdvect]);
    SetDaFireConstants(p);
    RCache.set_c(strTimeStep, timestep);
    RCache.set_c(strModulate, m_fDecay);
    RCache.set_c(strForward, 1.0f);
    m_pGrid->DrawSlices();
}

void CFluidManager::AdvectVelocityDaFire(float timestep, const CFluidData::DaFireParams& p)
{
    static shared_str strModulate("modulate");
    static shared_str strTimeStep("timestep");
    static shared_str strForward("forward");

    PIX_EVENT(AdvectVelocityDaFire);

    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_VELOCITY1]);
    RCache.set_Element(m_SimulationTechnique[SS_DaFireAdvectVel]);
    SetDaFireConstants(p);
    RCache.set_c(strTimeStep, timestep);
    RCache.set_c(strModulate, 1.0f);
    RCache.set_c(strForward, 1.0f);
    m_pGrid->DrawSlices();
}

void CFluidManager::ComputeVelocityDivergenceDaFire(const CFluidData::DaFireParams& p)
{
    PIX_EVENT(ComputeVelocityDivergenceDaFire);

    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR]);
    RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR], {});
    RCache.set_Element(m_SimulationTechnique[SS_DaFireDivergence]);
    SetDaFireConstants(p);
    m_pGrid->DrawSlices();
}

bool CFluidManager::ComputeReady() const
{
    for (size_t i = 0; i < CK_Num; ++i)
    {
        if (!m_ComputeKernel[i])
            return false;
    }
    constexpr size_t written[] = {RENDER_TARGET_VELOCITY1, RENDER_TARGET_COLOR, RENDER_TARGET_TEMPSCALAR,
        RENDER_TARGET_TEMPVECTOR, RENDER_TARGET_TEMPPRESSURE, RENDER_TARGET_VELOCITY0, RENDER_TARGET_PRESSURE};
    for (size_t rtIndex : written)
    {
        if (!pUAViews[rtIndex])
            return false;
    }
    return true;
}

//	One kernel over the cells the slice draws cover (1..size-2 on every axis), four by four by four.
void CFluidManager::DispatchKernel(ComputeKernel kernel, size_t target, const std::function<void()>& setup, u32 brick)
{
    SPass& P = *m_ComputeKernel[kernel]->E[0]->passes[0];
    RCache.set_States(P.state);
    RCache.set_CS(P.cs);
    RCache.set_Constants(P.constants);
    RCache.set_Textures(P.T);
    if (setup)
        setup();

    auto* ctx = HW.get_context(RCache.context_id);
    gvk::UnorderedAccessView* uav = pUAViews[target];
    const UINT initial = ~0u;
    ctx->CSSetUnorderedAccessViews(0, 1, &uav, &initial);
    if (brick == 4)
        RCache.Compute(u32(m_iTextureWidth + 1) / 4, u32(m_iTextureHeight + 1) / 4, u32(m_iTextureDepth + 1) / 4);
    else
        RCache.Compute(u32(m_iTextureWidth - 2 + int(brick) - 1) / brick, u32(m_iTextureHeight - 2 + int(brick) - 1) / brick,
            u32(m_iTextureDepth - 2 + int(brick) - 1) / brick);
    gvk::UnorderedAccessView* none = nullptr;
    ctx->CSSetUnorderedAccessViews(0, 1, &none, &initial);
    RCache.clear_CS_resources();
}

//	The draw path's texture patch (find_texture_stage), on the kernel's own list.
void CFluidManager::BindKernelTexture(ComputeKernel kernel, const shared_str& name, size_t source)
{
    STextureList* T = &*(m_ComputeKernel[kernel]->E[0]->passes[0]->T);
    pRTTextures[source]->bind(RCache, T->find_texture_stage(name));
}

//	The campfire's step as compute: the passes of AdvectDaFire, AdvectVelocityDaFire, ApplyVorticityConfinement,
//	ComputeVelocityDivergenceDaFire, ComputePressure and ProjectVelocity in their order, with the same clears and
//	constants, each pixel shader run by a kernel over the same cells (PERF_DESIGN.md F2).
void CFluidManager::SimulateDaFireCompute(float timestep, const CFluidData::DaFireParams& p)
{
    static shared_str strModulate("modulate");
    static shared_str strTimeStep("timestep");
    static shared_str strForward("forward");
    static shared_str strEpsilon("epsilon");
    static shared_str strColorName(m_pEngineTextureNames[RENDER_TARGET_COLOR_IN]);
    static shared_str strPressureName(m_pEngineTextureNames[RENDER_TARGET_PRESSURE]);

    PIX_EVENT(simulate_fluid_compute);

    //  No volume may stay bound for output while a kernel reads or writes it; the context's pass
    //  ends now (a pending change would only reach it at the next draw).
    for (u32 i = 0; i < 4; ++i)
        RCache.set_RT(nullptr, i);
    RCache.set_ZB(nullptr);
    RCache.end_pass();

    //  Every kernel below writes every inner cell of its target, so a scratch volume needs its clear only while its
    //  outer layer may hold something else than zeros.
    const bool clear = !m_bScratchZeroEdges;
    m_bScratchZeroEdges = true;

    //  AdvectDaFire: the forward and backward plain advections, then the campfire's own.
    if (clear)
    {
        RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR], {});
        RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPSCALAR], {});
    }
    DispatchKernel(CK_Advect, RENDER_TARGET_TEMPVECTOR, [&] {
        RCache.set_c(strTimeStep, timestep);
        RCache.set_c(strModulate, 1.0f);
        RCache.set_c(strForward, 1.0f);
    });
    DispatchKernel(CK_Advect, RENDER_TARGET_TEMPSCALAR, [&] {
        BindKernelTexture(CK_Advect, strColorName, RENDER_TARGET_TEMPVECTOR);
        RCache.set_c(strTimeStep, timestep);
        RCache.set_c(strModulate, 1.0f);
        RCache.set_c(strForward, -1.0f);
    });
    DispatchKernel(CK_DaFireAdvect, RENDER_TARGET_COLOR, [&] {
        SetDaFireConstants(p);
        RCache.set_c(strTimeStep, timestep);
        RCache.set_c(strModulate, m_fDecay);
        RCache.set_c(strForward, 1.0f);
    });

    //  AdvectVelocityDaFire
    DispatchKernel(CK_DaFireAdvectVel, RENDER_TARGET_VELOCITY1, [&] {
        SetDaFireConstants(p);
        RCache.set_c(strTimeStep, timestep);
        RCache.set_c(strModulate, 1.0f);
        RCache.set_c(strForward, 1.0f);
    });

    //  ApplyVorticityConfinement: the confinement kernel adds its force to the velocity, as the draw's
    //  additive blend did.
    if (clear)
        RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR], {});
    DispatchKernel(CK_Vorticity, RENDER_TARGET_TEMPVECTOR, {});
    DispatchKernel(CK_Confinement, RENDER_TARGET_VELOCITY1, [&] {
        RCache.set_c(strEpsilon, m_fConfinementScale);
        RCache.set_c(strTimeStep, timestep);
    });

    //  ComputeVelocityDivergenceDaFire and ComputePressure: the Jacobi pairs ping-pong through a second volume. With
    //  the pressure's own pair that volume has the pressure's one channel, the divergence carries the six
    //  neighbours' boundary bits beside it and an iteration reads them there (the obstacles do not change within a
    //  step): eight reads a cell where there were fourteen, the same arithmetic.
    const bool fast = m_ComputeKernel[CK_DivergenceMask] && m_ComputeKernel[CK_JacobiFast];
    const ComputeKernel divergence = fast ? CK_DivergenceMask : CK_DaFireDivergence;
    const ComputeKernel jacobi = fast ? CK_JacobiFast : CK_Jacobi;
    const size_t pressure_temp = fast ? RENDER_TARGET_TEMPPRESSURE : RENDER_TARGET_TEMPSCALAR;
    if (clear)
        RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_TEMPVECTOR], {});
    DispatchKernel(divergence, RENDER_TARGET_TEMPVECTOR, [&] { SetDaFireConstants(p); });
    if (clear)
        RCache.ClearRT(pRenderTargetViews[pressure_temp], {});
    //  A pair of iterations a dispatch (fluid_step_jacobi_pair.cs: the first one's cells rounded to the volume's half
    //  float in group memory, its outer layer the scratch's zeros), as many pairs as end in the pressure's own volume;
    //  an odd last pair goes the one-iteration way.
    int pairs = p.m_iIterations / 2;
    if (fast && m_ComputeKernel[CK_JacobiPair])
    {
        for (int pair = 0; pair + 1 < pairs; pair += 2)
        {
            DispatchKernel(CK_JacobiPair, pressure_temp,
                [&] { BindKernelTexture(CK_JacobiPair, strPressureName, RENDER_TARGET_PRESSURE); }, 8);
            DispatchKernel(CK_JacobiPair, RENDER_TARGET_PRESSURE,
                [&] { BindKernelTexture(CK_JacobiPair, strPressureName, pressure_temp); }, 8);
        }
        pairs &= 1;
    }
    for (int iteration = 0; iteration < pairs; iteration++)
    {
        DispatchKernel(jacobi, pressure_temp, [&] { BindKernelTexture(jacobi, strPressureName, RENDER_TARGET_PRESSURE); });
        DispatchKernel(jacobi, RENDER_TARGET_PRESSURE, [&] { BindKernelTexture(jacobi, strPressureName, pressure_temp); });
    }

    //  ProjectVelocity
    DispatchKernel(CK_Project, RENDER_TARGET_VELOCITY0, [&] { RCache.set_c(strModulate, 1.0f); });
}

void CFluidManager::RenderFluid(CFluidData& FluidData)
{
    //  return;
    PIX_EVENT(render_fluid);

    //  Bind input texture
    gvk::Texture3D* pT = FluidData.GetTexture(CFluidData::VP_COLOR);
    pRTTextures[RENDER_TARGET_COLOR_IN]->surface_set(pT);
    _RELEASE(pT);

    //  Do rendering
    m_pRenderer->Draw(FluidData);

    //  Unbind input texture
    pRTTextures[RENDER_TARGET_COLOR_IN]->surface_set(nullptr);

    //  Restore render state
    CRenderTarget* pTarget = RImplementation.Target;
    pTarget->u_setrt(RCache, pTarget->rt_Generic_0_r, nullptr, nullptr, pTarget->rt_MSAADepth->pZRT[RCache.context_id]); // LDR RT

    RImplementation.rmNormal(RCache);
}

void CFluidManager::UpdateObstacles(const CFluidData& FluidData, float timestep)
{
    PIX_EVENT(Fluid_update_obstacles);
    //  Reset data
    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_OBSTACLES], 0);
    RCache.set_RT(pRenderTargetViews[RENDER_TARGET_OBSTVELOCITY], 1);
    RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_OBSTACLES], {}); // black
    RCache.ClearRT(pRenderTargetViews[RENDER_TARGET_OBSTVELOCITY], {}); // black

    m_pObstaclesHandler->ProcessObstacles(FluidData, timestep);

    //  Just reset render targets:
    //  later only rt 0 will be reassigned so rt1
    //  would be bound all the time
    //  Reset to avoid confusion.
    RCache.set_RT(nullptr, 0);
    RCache.set_RT(nullptr, 1);
}

#ifndef MASTER_GOLD
// Allow real-time config reload
void CFluidManager::RegisterFluidData(CFluidData* pData, const xr_string& SectionName)
{
    const size_t iDataNum = m_lstFluidData.size();

    size_t i;

    for (i = 0; i < iDataNum; ++i)
    {
        if (m_lstFluidData[i] == pData)
            break;
    }

    if (iDataNum == i)
    {
        m_lstFluidData.push_back(pData);
        m_lstSectionNames.push_back(SectionName);
    }
    else
    {
        m_lstSectionNames[i] = SectionName;
    }
}

void CFluidManager::DeregisterFluidData(CFluidData* pData)
{
    const size_t iDataNum = m_lstFluidData.size();

    size_t i;

    for (i = 0; i < iDataNum; ++i)
    {
        if (m_lstFluidData[i] == pData)
            break;
    }

    if (i != iDataNum)
    {
        xr_vector<xr_string>::iterator it1 = m_lstSectionNames.begin();
        xr_vector<CFluidData*>::iterator it2 = m_lstFluidData.begin();
        // it1.advance(i);
        it1 += i;
        it2 += i;

        m_lstSectionNames.erase(it1);
        m_lstFluidData.erase(it2);
    }
}

void CFluidManager::UpdateProfiles()
{
    const size_t iDataNum = m_lstFluidData.size();

    for (size_t i = 0; i < iDataNum; ++i)
    {
        m_lstFluidData[i]->ReparseProfile(m_lstSectionNames[i]);
    }
}

#endif // !MASTER_GOLD
} // namespace xray::render::RENDER_NAMESPACE
