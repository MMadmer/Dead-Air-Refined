#pragma once

#include "dx113DFluidRenderer.h"
#include "dx113DFluidData.h"

namespace xray::render::RENDER_NAMESPACE
{
class dx113DFluidGrid;
class dx113DFluidObstacles;
class dx113DFluidEmitters;

class dx113DFluidManager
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
        NUM_OWN_RENDER_TARGETS, //	Owns render targets only upt to this id.
        RENDER_TARGET_VELOCITY0 = NUM_OWN_RENDER_TARGETS, //	For textures generated from local data
        RENDER_TARGET_PRESSURE,
        RENDER_TARGET_COLOR_IN,
        NUM_RENDER_TARGETS
    };

public:
    dx113DFluidManager();
    ~dx113DFluidManager();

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
    void Update(dx113DFluidData& FluidData, float timestep);
    void RenderFluid(dx113DFluidData& FluidData);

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
    void RegisterFluidData(dx113DFluidData* pData, const xr_string& SectionName);
    void DeregisterFluidData(dx113DFluidData* pData);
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

private:
    //		Initialization
    void InitShaders();
    void DestroyShaders();

    void PrepareTexture(size_t rtIndex);
    void CreateRTTextureAndViews(size_t rtIndex, gvk::Texture3DDesc TexDesc);
    void DestroyRTTextureAndViews(size_t rtIndex);

    void Reset();

    //		Simlulation data initialisation
    void AttachFluidData(dx113DFluidData& FluidData);
    void DetachAndSwapFluidData(dx113DFluidData& FluidData);

    //	Simulation code
    void AdvectColorBFECC(float timestep, bool bTeperature);
    void AdvectColor(float timestep, bool bTeperature);
    void AdvectVelocity(float timestep, float fGravity);
    void ApplyVorticityConfinement(float timestep);
    void ApplyExternalForces(const dx113DFluidData& FluidData, float timestep);
    void ComputeVelocityDivergence(float timestep);
    void ComputePressure(float timestep, int iterations);
    void ProjectVelocity(float timestep);
    void UpdateObstacles(const dx113DFluidData& FluidData, float timestep);

    //	Campfire
    void SetDaFireConstants(const dx113DFluidData::DaFireParams& p) const;
    void AdvectDaFire(float timestep, const dx113DFluidData::DaFireParams& p);
    void AdvectVelocityDaFire(float timestep, const dx113DFluidData::DaFireParams& p);
    void ComputeVelocityDivergenceDaFire(const dx113DFluidData::DaFireParams& p);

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

    //
    dx113DFluidGrid* m_pGrid;
    dx113DFluidRenderer* m_pRenderer;
    dx113DFluidObstacles* m_pObstaclesHandler;
    dx113DFluidEmitters* m_pEmittersHandler;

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
    xr_vector<dx113DFluidData*> m_lstFluidData;
#endif
};

extern dx113DFluidManager FluidManager;
} // namespace xray::render::RENDER_NAMESPACE
