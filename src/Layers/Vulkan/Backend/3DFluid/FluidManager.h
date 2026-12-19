#pragma once

#include "FluidRenderer.h"
#include "FluidData.h"

#include <functional>

namespace xray::render::RENDER_NAMESPACE
{
class CFluidGrid;
class CFluidObstacles;
class CFluidEmitters;

class CFluidManager
{
public:
    enum RENDER_TARGET
    {
        RENDER_TARGET_VELOCITY1 = 0,
        RENDER_TARGET_COLOR, //	Swap with object's
        RENDER_TARGET_OBSTACLES,
        RENDER_TARGET_OBSTVELOCITY,
        RENDER_TARGET_TEMPSCALAR,
        RENDER_TARGET_TEMPVECTOR,
        // The pressure's own second volume: one channel, where the four-channel temporary scalar carried four times
        // the bytes its iterations read and write.
        RENDER_TARGET_TEMPPRESSURE,
        NUM_OWN_RENDER_TARGETS, //	Owns render targets only upt to this id.
        RENDER_TARGET_VELOCITY0 = NUM_OWN_RENDER_TARGETS, //	For textures generated from local data
        RENDER_TARGET_PRESSURE,
        RENDER_TARGET_COLOR_IN,
        NUM_RENDER_TARGETS
    };

public:
    CFluidManager();
    ~CFluidManager();

    //		Manager setup
    void Initialize(int width, int height, int depth);
    void Destroy();
    //  Level change: new surfaces for the same textures. See the note on the definition.
    void RebindResources();
    void SetScreenSize(int width, int height)
    {
        if (m_bInited)
            m_pRenderer->SetScreenSize(width, height);
    }

    //		Interface for fluid volume
    void Update(CFluidData& FluidData, float timestep);
    void RenderFluid(CFluidData& FluidData);

    //		Interface for blenders
    int GetTextureWidth() const { return m_iTextureWidth; }
    int GetTextureHeight() const { return m_iTextureHeight; }
    int GetTextureDepth() const { return m_iTextureDepth; }
    //	float	GetDecay() { return m_fDecay; }
    float GetImpulseSize() const { return m_fImpulseSize; }
    static LPCSTR* GetEngineTextureNames() { return m_pEngineTextureNames; }
    static LPCSTR* GetShaderTextureNames() { return m_pShaderTextureNames; }

#ifndef MASTER_GOLD
    // Allow real-time config reload
    void RegisterFluidData(CFluidData* pData, const xr_string& SectionName);
    void DeregisterFluidData(CFluidData* pData);
    void UpdateProfiles();
#endif

private:
    enum SimulationShader
    {
        SS_Advect = 0,
        SS_AdvectBFECC,
        SS_AdvectTemp,
        SS_AdvectBFECCTemp,

        SS_AdvectVel,
        SS_AdvectVelGravity,

        SS_Vorticity,
        SS_Confinement,
        SS_Divergence,
        SS_Jacobi,
        SS_Project,

        //	The campfire's own passes: the field step carries combustion, the velocity step
        //	carries buoyancy, the surface jet and the wind, and the divergence step carries
        //	the volume the reaction makes out of the wood.
        SS_DaFireAdvect,
        SS_DaFireAdvectVel,
        SS_DaFireDivergence,

        SS_NumShaders
    };

    //	The campfire's step as compute (PERF_DESIGN.md F2): one kernel per pixel shader.
    enum ComputeKernel
    {
        CK_Advect = 0,
        CK_DaFireAdvect,
        CK_DaFireAdvectVel,
        CK_Vorticity,
        CK_Confinement,
        CK_DaFireDivergence,
        CK_Jacobi,
        CK_Project,
        CK_Num,
        // The pressure's own pair: used when both are there.
        CK_DivergenceMask = CK_Num,
        CK_JacobiFast,
        // Two of the pressure's iterations a dispatch, over bricks with their halo in group memory.
        CK_JacobiPair,
        CK_Total
    };

private:
    //		Initialization
    void InitShaders();
    void DestroyShaders();

    void PrepareTexture(size_t rtIndex);
    void CreateRTTextureAndViews(size_t rtIndex, gvk::Texture3DDesc TexDesc);
    void DestroyRTTextureAndViews(size_t rtIndex);

    void Reset();

    //		Simlulation data initialisation
    void AttachFluidData(CFluidData& FluidData);
    void DetachAndSwapFluidData(CFluidData& FluidData);

    //	Simulation code
    void AdvectColorBFECC(float timestep, bool bTeperature);
    void AdvectColor(float timestep, bool bTeperature);
    void AdvectVelocity(float timestep, float fGravity);
    void ApplyVorticityConfinement(float timestep);
    void ApplyExternalForces(const CFluidData& FluidData, float timestep);
    void ComputeVelocityDivergence(float timestep);
    void ComputePressure(float timestep, int iterations);
    void ProjectVelocity(float timestep);
    void UpdateObstacles(const CFluidData& FluidData, float timestep);

    //	Campfire
    void SetDaFireConstants(const CFluidData::DaFireParams& p) const;
    void AdvectDaFire(float timestep, const CFluidData::DaFireParams& p);
    void AdvectVelocityDaFire(float timestep, const CFluidData::DaFireParams& p);
    void ComputeVelocityDivergenceDaFire(const CFluidData::DaFireParams& p);

    //	The campfire's step as compute
    bool ComputeReady() const;
    void SimulateDaFireCompute(float timestep, const CFluidData::DaFireParams& p);
    void DispatchKernel(ComputeKernel kernel, size_t target, const std::function<void()>& setup, u32 brick = 4);
    void BindKernelTexture(ComputeKernel kernel, const shared_str& name, size_t source);

private:
    bool m_bInited;

    gvk::Format RenderTargetFormats[NUM_RENDER_TARGETS];
    //	The obstacle texture we own, kept by hand: the campfire lends its own voxelised level
    //	to that slot for the length of an update, and asking the texture object to hand its
    //	surface back would send it looking for a file of that name on disk.
    gvk::Texture3D* m_pOwnObstacles{};
    //	And the colour surface it currently holds: this one is swapped with the volume's every
    //	frame, so it cannot be a fixed pointer - it is simply tracked through the swap.
    gvk::Texture3D* m_pColorSurface{};
    gvk::RenderTargetView* pRenderTargetViews[NUM_RENDER_TARGETS];
    ref_texture pRTTextures[NUM_RENDER_TARGETS];
    static LPCSTR m_pEngineTextureNames[NUM_RENDER_TARGETS];
    static LPCSTR m_pShaderTextureNames[NUM_RENDER_TARGETS];

    ref_selement m_SimulationTechnique[SS_NumShaders];
    //	The compute step's kernels and the storage views of the volumes it writes; empty where the kernels did not compile.
    ref_shader m_ComputeKernel[CK_Total];
    gvk::UnorderedAccessView* pUAViews[NUM_RENDER_TARGETS]{};
    //	The scratch volumes' outer cells and the obstacle velocity hold zeros: no kernel and no slice draw writes the
    //	outer layer, and only the stock volumes' obstacles write the velocity. Their clears are then skipped.
    bool m_bScratchZeroEdges{};
    bool m_bObstVelocityZero{};

    //
    CFluidGrid* m_pGrid;
    CFluidRenderer* m_pRenderer;
    CFluidObstacles* m_pObstaclesHandler;
    CFluidEmitters* m_pEmittersHandler;

    //	Simulation options
    int m_nIterations;
    bool m_bUseBFECC;
    float m_fSaturation;
    bool m_bAddDensity;
    float m_fImpulseSize;
    float m_fConfinementScale;
    float m_fDecay;

    //	Volume textures dimensions
    int m_iTextureWidth;
    int m_iTextureHeight;
    int m_iTextureDepth;

#ifndef MASTER_GOLD
    // Allow real-time config reload
    xr_vector<xr_string> m_lstSectionNames;
    xr_vector<CFluidData*> m_lstFluidData;
#endif
};

extern CFluidManager FluidManager;
} // namespace xray::render::RENDER_NAMESPACE
