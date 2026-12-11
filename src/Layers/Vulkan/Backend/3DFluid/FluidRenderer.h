#pragma once

#include "FluidData.h"

namespace xray::render::RENDER_NAMESPACE
{

class CFluidRenderer
{
public:
    enum Renderer_RT
    {
        RRT_RayDataTex = 0,
        RRT_RayDataTexSmall,
        RRT_RayCastTex,
        RRT_EdgeTex,
        RRT_NumRT
    };

public:
    CFluidRenderer();
    ~CFluidRenderer();

    void Initialize(int gridWidth, int gridHeight, int gridDepth);
    void Destroy();
    //  Level change: the jitter and HHGG surfaces again, same CTextures.
    void RebindResources();

    void SetScreenSize(int width, int height);

    void Draw(const CFluidData& FluidData);

    static LPCSTR* GetRTNames() { return m_pRTNames; }
    static LPCSTR* GetResourceRTNames() { return m_pResourceRTNames; }
private:
    enum RendererShader
    {
        RS_CompRayData_Back = 0,
        RS_CompRayData_Front,
        RS_QuadDownSampleRayDataTexture,
        RS_QuadClear, // zero inside the scissor rectangle (PERF_DESIGN.md F1)

        RS_QuadEdgeDetect,
        RS_QuadRaycastFog,
        RS_QuadRaycastCopyFog,
        RS_QuadRaycastFire,
        RS_QuadRaycastCopyFire,

        RS_QuadRaycastDaFire,
        RS_QuadRaycastCopyDaFire,

        RS_NumShaders
    };

    struct FogLighting
    {
        Fvector3 m_vLightIntencity;

        void Reset() { ZeroMemory(this, sizeof(*this)); }
    };

private:
    void InitShaders();
    void DestroyShaders();

    void CreateGridBox();
    void CreateScreenQuad();
    void CreateJitterTexture();
    void CreateHHGGTexture();

    void CalculateRenderTextureSize(int screenWidth, int screenHeight);
    void CreateRayDataResources(int width, int height);
    void PrepareCBuffer(const CFluidData &FluidData, u32 RTWidth, u32 RTHeight);

    void ComputeRayData(const CFluidData &FluidData);
    void ComputeEdgeTexture(const CFluidData &FluidData);

    void DrawScreenQuad();
    void DrawBox();
    bool ComputeScreenRects(const CFluidData& FluidData);

    void CalculateLighting(const CFluidData& FluidData, FogLighting& LightData);
    void SetDaFireConstants(const CFluidData::DaFireParams& p, const FogLighting& light);

private:
    bool m_bInited;

    Fvector3 m_vGridDim;
    float m_fMaxDim;

    int m_iRenderTextureWidth;
    int m_iRenderTextureHeight;
    // The screen the ray targets are made for by the first volume drawn (some 90 MB at 1440p a level without one spares).
    int m_screenWidth{}, m_screenHeight{};

    Fmatrix m_gridMatrix;

    gvk::LegacyFormat RTFormats[RRT_NumRT];
    ref_rt RT[RRT_NumRT];
    static LPCSTR m_pRTNames[RRT_NumRT];
    static LPCSTR m_pResourceRTNames[RRT_NumRT];

    ref_selement m_RendererTechnique[RS_NumShaders];

    // The volume's box on the screen (PERF_DESIGN.md F1): its rectangle on the full-size targets, its
    // rectangle on the small ones and the full-size rectangle the small passes read; valid while
    // m_bScissor is set during Draw.
    bool m_bScissor{};
    Irect m_rcFull{}, m_rcSmall{}, m_rcClear{};

    ref_texture m_JitterTexture;
    ref_texture m_HHGGTexture;

    ref_geom m_GeomGridBox;
    VertexStagingBuffer m_pGridBoxVertexBuffer;
    IndexStagingBuffer m_pGridBoxIndexBuffer;
    int m_iGridBoxVertNum;
    int m_iGridBoxFaceNum;

    ref_geom m_GeomQuadVertex;
    VertexStagingBuffer m_pQuadVertexBuffer;

    //	Cache vectors to avoid memory reallocations
    //	TODO: DX11: Reserve memory on object creation
    xr_vector<ISpatial*> m_lstRenderables;
};
} // namespace xray::render::RENDER_NAMESPACE
