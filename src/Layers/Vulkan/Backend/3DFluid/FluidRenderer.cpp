#include "stdafx.h"
#include "FluidRenderer.h"
#include "FluidBlenders.h"
#include "Layers/Vulkan/Render/BufferUtils.h"
#include "FluidData.h"

#include "Layers/Vulkan/Core/gvk_simd.h"

namespace xray::render::RENDER_NAMESPACE
{
using namespace gvk::simd;

struct VsInput
{
    Fvector pos;
};

LPCSTR CFluidRenderer::m_pRTNames[RRT_NumRT] = {
    "$user$rayDataTex", "$user$rayDataTexSmall", "$user$rayCastTex", "$user$edgeTex"};

LPCSTR CFluidRenderer::m_pResourceRTNames[RRT_NumRT] = {"rayDataTex", "rayDataTexSmall", "rayCastTex", "edgeTex"};

CFluidRenderer::CFluidRenderer() : m_bInited(false)
{
    RTFormats[RRT_RayDataTex] = gvk::FMT_A32B32G32R32F;
    RTFormats[RRT_RayDataTexSmall] = gvk::FMT_A32B32G32R32F;
    RTFormats[RRT_RayCastTex] = gvk::FMT_A32B32G32R32F;
    RTFormats[RRT_EdgeTex] = gvk::FMT_R32F;
}

CFluidRenderer::~CFluidRenderer() { Destroy(); }
void CFluidRenderer::Initialize(int gridWidth, int gridHeight, int gridDepth)
{
    Destroy();

    m_vGridDim[0] = float(gridWidth);
    m_vGridDim[1] = float(gridHeight);
    m_vGridDim[2] = float(gridDepth);

    m_fMaxDim = _max(_max(m_vGridDim[0], m_vGridDim[1]), m_vGridDim[2]);

    // Initialize the grid offset matrix
    {
        // Make a scale matrix to scale the unit-sided box to be unit-length on the
        //  side/s with maximum dimension
        const auto scaleM = Scaling(m_vGridDim[0] / m_fMaxDim, m_vGridDim[1] / m_fMaxDim, m_vGridDim[2] / m_fMaxDim);
        // offset grid to be centered at origin
        const auto translationM = Translation(-0.5, -0.5, -0.5);
        StoreFloat4x4(reinterpret_cast<Float4x4*>(&m_gridMatrix), translationM * scaleM);
        // m_gridMatrix.scale(m_vGridDim[0] / m_fMaxDim, m_vGridDim[1] / m_fMaxDim, m_vGridDim[2] / m_fMaxDim);
        // m_gridMatrix.translate_over(-0.5, -0.5, -0.5);
    }

    InitShaders();
    CreateGridBox();
    CreateScreenQuad();
    CreateJitterTexture();
    CreateHHGGTexture();

    m_bInited = true;
}

void CFluidRenderer::RebindResources()
{
    if (!m_bInited)
        return;
    //  Both fetch the same named CTexture the shaders already point at and hand it a new
    //  surface, so nothing the compiled passes hold can go stale.
    CreateJitterTexture();
    CreateHHGGTexture();
}

void CFluidRenderer::Destroy()
{
    if (!m_bInited)
        return;

    m_JitterTexture = nullptr;
    m_HHGGTexture = nullptr;

    m_GeomQuadVertex = nullptr;
    m_pQuadVertexBuffer.Release();

    m_GeomGridBox = nullptr;
    m_pGridBoxVertexBuffer.Release();
    m_pGridBoxIndexBuffer.Release();

    DestroyShaders();
}

void CFluidRenderer::InitShaders()
{
    {
        CBlender_fluid_raydata Blender;
        ref_shader shader;
        shader.create(&Blender, "null");
        for (size_t i = 0; i < 3; ++i)
            m_RendererTechnique[RS_CompRayData_Back + i] = shader->E[i];
        m_RendererTechnique[RS_QuadClear] = shader->E[3];
    }

    {
        CBlender_fluid_raycast Blender;
        ref_shader shader;
        shader.create(&Blender, "null");
        for (size_t i = 0; i < 5; ++i)
            m_RendererTechnique[RS_QuadEdgeDetect + i] = shader->E[i];
    }

    {
        CBlender_fluid_dafire_ray Blender;
        ref_shader shader;
        shader.create(&Blender, "null");
        for (size_t i = 0; i < 2; ++i)
            m_RendererTechnique[RS_QuadRaycastDaFire + i] = shader->E[i];
    }
}

void CFluidRenderer::DestroyShaders()
{
    for (size_t i = 0; i < RS_NumShaders; ++i)
    {
        //	Release shader's element.
        m_RendererTechnique[i] = nullptr;
    }
}

void CFluidRenderer::CreateGridBox()
{
    VsInput vertices[] =
    {
        { 0, 0, 0 },
        { 0, 0, 1 },
        { 0, 1, 0 },
        { 0, 1, 1 },
        { 1, 0, 0 },
        { 1, 0, 1 },
        { 1, 1, 0 },
        { 1, 1, 1 },
    };
    m_iGridBoxVertNum = sizeof(vertices) / sizeof(vertices[0]);

    m_pGridBoxVertexBuffer.Create(sizeof(vertices));
    u8* pData = static_cast<u8*>(m_pGridBoxVertexBuffer.Map());
    CopyMemory(pData, vertices, sizeof(vertices));
    m_pGridBoxVertexBuffer.Unmap(true);

    // Create index buffer
    u16 indices[] = {
        0, 4, 1, 1, 4, 5, 0, 1, 2, 2, 1, 3, 4, 6, 5, 6, 7, 5, 2, 3, 6, 3, 7, 6, 1, 5, 3, 3, 5, 7, 0, 2, 4, 2, 6, 4};
    m_iGridBoxFaceNum = (sizeof(indices) / sizeof(indices[0])) / 3;

    m_pGridBoxIndexBuffer.Create(sizeof(indices));
    pData = static_cast<u8*>(m_pGridBoxIndexBuffer.Map());
    CopyMemory(pData, indices, sizeof(indices));
    m_pGridBoxIndexBuffer.Unmap(true);

    // Define the input layout
    static gvk::VertexElement layout[] = {
        {0, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0}, gvk::DECL_END()};

    // Create the input layout
    m_GeomGridBox.create(layout, m_pGridBoxVertexBuffer, m_pGridBoxIndexBuffer);
}

void CFluidRenderer::CreateScreenQuad()
{
    // Create our quad input layout
    static gvk::VertexElement quadlayout[] = {
        {0, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0}, gvk::DECL_END()};

    // Create a screen quad for all render to texture operations
    VsInput svQuad[4]
    {
        { -1.0f,  1.0f, 0.0f },
        {  1.0f,  1.0f, 0.0f },
        { -1.0f, -1.0f, 0.0f },
        {  1.0f, -1.0f, 0.0f }
    };

    m_pQuadVertexBuffer.Create(sizeof(svQuad));
    u8* pData = static_cast<u8*>(m_pQuadVertexBuffer.Map());
    CopyMemory(pData, svQuad, sizeof(svQuad));
    m_pQuadVertexBuffer.Unmap(true);
    m_GeomQuadVertex.create(quadlayout, m_pQuadVertexBuffer, nullptr);
}

void CFluidRenderer::CreateJitterTexture()
{
    u8 data[256 * 256];
    for (int i = 0; i < 256 * 256; i++)
    {
        data[i] = (unsigned char)(rand() / float(RAND_MAX) * 256);
    }

    gvk::Texture2DDesc desc;
    desc.Width = 256;
    desc.Height = 256;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = gvk::FORMAT_R8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;

    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;

    gvk::SubresourceData dataDesc;
    dataDesc.pSysMem = data;
    dataDesc.SysMemPitch = 256;

    gvk::Texture2D* NoiseTexture = nullptr;

    CHK_DX(HW.pDevice->CreateTexture2D(&desc, &dataDesc, &NoiseTexture));

    m_JitterTexture = RImplementation.Resources->_CreateTexture("$user$NVjitterTex");
    m_JitterTexture->surface_set(NoiseTexture);

    _RELEASE(NoiseTexture);
}

namespace
{
// cubic b-spline
float bsW0(float a) { return (1.0f / 6.0f * (-(a * a * a) + (3.0f * a * a) - (3.0f * a) + 1.0f)); }
float bsW1(float a) { return (1.0f / 6.0f * ((3.0f * a * a * a) - (6.0f * a * a) + 4.0f)); }
float bsW2(float a) { return (1.0f / 6.0f * (-(3.0f * a * a * a) + (3.0f * a * a) + (3.0f * a) + 1.0f)); }
float bsW3(float a) { return (1.0f / 6.0f * a * a * a); }
float g0(float a) { return (bsW0(a) + bsW1(a)); }
float g1(float a) { return (bsW2(a) + bsW3(a)); }
float h0texels(float a) { return (1.0f + a - (bsW1(a) / (bsW0(a) + bsW1(a)))); }
float h1texels(float a) { return (1.0f - a + (bsW3(a) / (bsW2(a) + bsW3(a)))); }
}

void CFluidRenderer::CreateHHGGTexture()
{
    static const int iNumSamples = 16;
    float data[4 * iNumSamples];
    Half converted[std::size(data)];

    for (int i = 0; i < iNumSamples; i++)
    {
        float a = i / (float)(iNumSamples - 1);
        data[4 * i] = -h0texels(a);
        data[4 * i + 1] = h1texels(a);
        data[4 * i + 2] = 1.0f - g0(a);
        data[4 * i + 3] = g0(a);
    }

    //	Min value is -1
    //	Max value is +1
    FloatToHalfStream(converted, sizeof(Half), data, sizeof(float), std::size(data));

    gvk::Texture1DDesc desc;
    desc.Width = iNumSamples;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = gvk::FORMAT_R16G16B16A16_FLOAT;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;

    gvk::SubresourceData dataDesc;
    dataDesc.pSysMem = converted;
    dataDesc.SysMemPitch = sizeof(converted);

    gvk::Texture1D* HHGGTexture = nullptr;

    CHK_DX(HW.pDevice->CreateTexture1D(&desc, &dataDesc, &HHGGTexture));

    m_HHGGTexture = RImplementation.Resources->_CreateTexture("$user$NVHHGGTex");
    m_HHGGTexture->surface_set(HHGGTexture);

    _RELEASE(HHGGTexture);
}

void CFluidRenderer::SetScreenSize(int width, int height)
{
    m_screenWidth = width;
    m_screenHeight = height;
    for (ref_rt& rt : RT)
        rt = nullptr;
}
void CFluidRenderer::CalculateRenderTextureSize(int screenWidth, int screenHeight)
{
    int maxProjectedSide = _max(int(3.0 * _sqrt(3.0) * m_fMaxDim), _max(screenWidth, screenHeight) / 2);
    int maxScreenDim = _max(screenWidth, screenHeight);

    float screenAspectRatio = ((float)screenWidth) / screenHeight;

    if (maxScreenDim > maxProjectedSide)
    {
        if (screenHeight > screenWidth)
        {
            m_iRenderTextureHeight = maxProjectedSide;
            m_iRenderTextureWidth = (int)(screenAspectRatio * maxProjectedSide);
        }
        else
        {
            m_iRenderTextureWidth = maxProjectedSide;
            m_iRenderTextureHeight = (int)((1.0f / screenAspectRatio) * maxProjectedSide);
        }
    }
    else
    {
        m_iRenderTextureWidth = screenWidth;
        m_iRenderTextureHeight = screenHeight;
    }
}

void CFluidRenderer::CreateRayDataResources(int width, int height)
{
    // find a good resolution for raycasting purposes
    CalculateRenderTextureSize(width, height);

    RT[0] = nullptr;
    RT[0].create(m_pRTNames[0], width, height, RTFormats[0]);

    for (size_t i = 1; i < RRT_NumRT; ++i)
    {
        RT[i] = nullptr;
        RT[i].create(m_pRTNames[i], m_iRenderTextureWidth, m_iRenderTextureHeight, RTFormats[i]);
    }
}

void CFluidRenderer::Draw(const CFluidData& FluidData)
{
    static shared_str strDiffuseLight("DiffuseLight");

    //	We don't need ZB anyway
    RCache.set_ZB(nullptr);

    CRenderTarget* pTarget = RImplementation.Target;
    const CFluidData::Settings& VolumeSettings = FluidData.GetSettings();
    const bool bRenderFire = (VolumeSettings.m_SimulationType == CFluidData::ST_FIRE);
    const bool bRenderDaFire = (VolumeSettings.m_SimulationType == CFluidData::ST_DA_FIRE);

    FogLighting LightData;

    CalculateLighting(FluidData, LightData);

    if (!RT[RRT_RayDataTex] && m_screenWidth && m_screenHeight)
        CreateRayDataResources(m_screenWidth, m_screenHeight);
    for (const ref_rt& rt : RT)
        if (!rt || !rt->pRT)
            return;

    m_bScissor = m_RendererTechnique[RS_QuadClear] && ComputeScreenRects(FluidData);

    //	Set shader element to set up all necessary constants to constant buffer
    //	If you change constant buffer layout make sure this hack works ok.
    RCache.set_Element(m_RendererTechnique[RS_CompRayData_Back]);

    // Ray cast and render to a temporary buffer
    //=========================================================================

    // Compute the ray data required by the raycasting pass below.
    //  This function will render to a buffer of float4 vectors, where
    //  xyz is starting position of the ray in grid space
    //  w is the length of the ray in view space
    ComputeRayData(FluidData);

    // Do edge detection on this image to find any
    //  problematic areas where we need to raycast at higher resolution
    ComputeEdgeTexture(FluidData);

    // Raycast into the temporary render target:
    //  raycasting is done at the smaller resolution, using a fullscreen quad
    //  Bound to its rectangle the quad still writes every texel the passes below read: no clear.
    pTarget->u_setrt(RCache, RT[RRT_RayCastTex], nullptr, nullptr, nullptr); // LDR RT
    if (!m_bScissor)
        RCache.ClearRT(RT[RRT_RayCastTex], {}); // black

    RImplementation.rmNormal(RCache);

    if (bRenderDaFire)
        RCache.set_Element(m_RendererTechnique[RS_QuadRaycastDaFire]);
    else if (bRenderFire)
        RCache.set_Element(m_RendererTechnique[RS_QuadRaycastFire]);
    else
        RCache.set_Element(m_RendererTechnique[RS_QuadRaycastFog]);

    PrepareCBuffer(FluidData, m_iRenderTextureWidth, m_iRenderTextureHeight);
    if (bRenderDaFire)
        SetDaFireConstants(VolumeSettings.m_DaFire, LightData);
    if (m_bScissor)
        RCache.set_Scissor(&m_rcSmall);
    DrawScreenQuad();

    // Render to the back buffer sampling from the raycast texture that we just created
    //  If and edge was detected at the current pixel we will raycast again to avoid
    //  smoke aliasing artifacts at scene edges
    pTarget->u_setrt(RCache, pTarget->rt_Generic_0_r, nullptr, nullptr, pTarget->rt_MSAADepth->pZRT[RCache.context_id]); // LDR RT

    if (bRenderDaFire)
        RCache.set_Element(m_RendererTechnique[RS_QuadRaycastCopyDaFire]);
    else if (bRenderFire)
        RCache.set_Element(m_RendererTechnique[RS_QuadRaycastCopyFire]);
    else
        RCache.set_Element(m_RendererTechnique[RS_QuadRaycastCopyFog]);

    RImplementation.rmNormal(RCache);

    PrepareCBuffer(FluidData, Device.dwRenderWidth, Device.dwRenderHeight);
    RCache.set_c(strDiffuseLight, LightData.m_vLightIntencity.x, LightData.m_vLightIntencity.y,
        LightData.m_vLightIntencity.z, 1.0f);
    if (bRenderDaFire)
        SetDaFireConstants(VolumeSettings.m_DaFire, LightData);

    if (m_bScissor)
        RCache.set_Scissor(&m_rcFull);
    DrawScreenQuad();
    if (m_bScissor)
    {
        RCache.set_Scissor(nullptr);
        m_bScissor = false;
    }
}

// F1 (PERF_DESIGN.md 4.3). Outside the grid box the ray data is zero, and every pass of the draw
// then writes what a zero ray gives, which the composite adds as nothing. So each pass is bound to
// the box's rectangle on its target, widened until every texel a pass reads inside its rectangle
// was written this frame by the pass before it: the composite reads the small targets one texel
// around its own position (bilinear taps), the edge detection one texel around (its 3x3 kernel),
// and the small passes read the full-size ray data at their own position. False leaves the draw
// unbound: a corner on or behind the eye plane (the box may then cover any part of the screen), or
// a box off the screen.
bool CFluidRenderer::ComputeScreenRects(const CFluidData& FluidData)
{
    const int width = int(RT[RRT_RayDataTex]->dwWidth);
    const int height = int(RT[RRT_RayDataTex]->dwHeight);
    const int small_width = m_iRenderTextureWidth;
    const int small_height = m_iRenderTextureHeight;
    if (width <= 0 || height <= 0 || small_width <= 0 || small_height <= 0)
        return false;

    // The transform of the box's vertices exactly as PrepareCBuffer hands it to the shaders.
    const Mat4 gridWorld = LoadFloat4x4(reinterpret_cast<const Float4x4*>(&FluidData.GetTransform()));
    const Mat4 View = LoadFloat4x4(reinterpret_cast<const Float4x4*>(&RCache.xforms.m_v));
    const Mat4 Projection = LoadFloat4x4(reinterpret_cast<const Float4x4*>(&RCache.xforms.m_p));
    const Mat4 gridMatrix = LoadFloat4x4(reinterpret_cast<const Float4x4*>(&m_gridMatrix));
    const Mat4 WorldViewProjection = (gridMatrix * (gridWorld * View)) * Projection;

    float min_x = flt_max, min_y = flt_max, max_x = -flt_max, max_y = -flt_max;
    for (u32 corner = 0; corner < 8; ++corner)
    {
        Fvector4 clip;
        StoreFloat4(reinterpret_cast<Float4*>(&clip),
            Transform3(Set(float(corner & 1), float((corner >> 1) & 1), float((corner >> 2) & 1), 1.f),
                WorldViewProjection));
        if (!(clip.w > 1e-4f))
            return false;
        const float x = (clip.x / clip.w * 0.5f + 0.5f) * float(width);
        const float y = (0.5f - clip.y / clip.w * 0.5f) * float(height);
        min_x = _min(min_x, x);
        max_x = _max(max_x, x);
        min_y = _min(min_y, y);
        max_y = _max(max_y, y);
    }
    // The projected corners are far outside the screen for a box close to the eye plane: keep the
    // integers sane before rounding.
    constexpr float limit = 1048576.f;
    min_x = std::clamp(min_x, -limit, limit);
    max_x = std::clamp(max_x, -limit, limit);
    min_y = std::clamp(min_y, -limit, limit);
    max_y = std::clamp(max_y, -limit, limit);

    // Two pixels beyond the rounded box for the rounding of the projection.
    constexpr int pad = 2;
    m_rcFull.left = std::clamp(int(floorf(min_x)) - pad, 0, width);
    m_rcFull.top = std::clamp(int(floorf(min_y)) - pad, 0, height);
    m_rcFull.right = std::clamp(int(ceilf(max_x)) + pad, 0, width);
    m_rcFull.bottom = std::clamp(int(ceilf(max_y)) + pad, 0, height);
    if (m_rcFull.left >= m_rcFull.right || m_rcFull.top >= m_rcFull.bottom)
        return false;

    // Three texels around on the small targets: one for the composite's taps, one for the edge
    // kernel's, one for the rounding between the two sizes.
    constexpr int margin = 3;
    const auto to_small = [](int v, int from, int to) { return int((s64(v) * to) / from); };
    const auto to_small_up = [](int v, int from, int to) { return int((s64(v) * to + from - 1) / from); };
    m_rcSmall.left = std::clamp(to_small(m_rcFull.left, width, small_width) - margin, 0, small_width);
    m_rcSmall.top = std::clamp(to_small(m_rcFull.top, height, small_height) - margin, 0, small_height);
    m_rcSmall.right = std::clamp(to_small_up(m_rcFull.right, width, small_width) + margin, 0, small_width);
    m_rcSmall.bottom = std::clamp(to_small_up(m_rcFull.bottom, height, small_height) + margin, 0, small_height);

    // The full-size ray data the small passes read (point taps at their texels' centres), and the
    // composite's own rectangle.
    m_rcClear.left = _min(m_rcFull.left, std::clamp(to_small(m_rcSmall.left, small_width, width) - 1, 0, width));
    m_rcClear.top = _min(m_rcFull.top, std::clamp(to_small(m_rcSmall.top, small_height, height) - 1, 0, height));
    m_rcClear.right =
        _max(m_rcFull.right, std::clamp(to_small_up(m_rcSmall.right, small_width, width) + 1, 0, width));
    m_rcClear.bottom =
        _max(m_rcFull.bottom, std::clamp(to_small_up(m_rcSmall.bottom, small_height, height) + 1, 0, height));
    return true;
}

//	The look of the campfire's volume: how hard the hot soot radiates, how much the plume
//	swallows, and the light the fire throws back into its own smoke.
void CFluidRenderer::SetDaFireConstants(const CFluidData::DaFireParams& p, const FogLighting& light)
{
    static shared_str strA("da_fr_a");
    static shared_str strB("da_fr_b");
    static shared_str strC("da_fr_c");
    static shared_str strD("da_fr_d");
    static shared_str strE("da_fr_e");
    static shared_str strF("da_fr_f");
    static shared_str strG("da_fr_g");
    static shared_str strH("da_fr_h");

    RCache.set_c(strA, p.m_fEmission, p.m_fAbsorb, p.m_fAlbedo, p.m_fEmber);
    RCache.set_c(strB, p.m_vFireLight.x, p.m_vFireLight.y, p.m_vFireLight.z, p.m_fCoreT);
    RCache.set_c(strC, p.m_fSmokeGain, p.m_fHotAbsorb, p.m_fTime, p.m_fFade);
    RCache.set_c(strD, p.m_vSunStep.x, p.m_vSunStep.y, p.m_vSunStep.z, p.m_fShadow);
    RCache.set_c(strE, p.m_vSunColor.x, p.m_vSunColor.y, p.m_vSunColor.z, p.m_fEmisPow);
    RCache.set_c(strF, p.m_fEdgeFade, float(m_iRenderTextureWidth), float(m_iRenderTextureHeight), 0.f);
    RCache.set_c(strG, p.m_fRenderTime, p.m_fCellMetres, p.m_fDetail, p.m_fDetailTile);
    RCache.set_c(strH, p.m_fCeiling, p.m_fDetailRise, p.m_fSootGlow, p.m_fBurnScale);
    (void)light;
}

void CFluidRenderer::ComputeRayData(const CFluidData &FluidData)
{
    CRenderTarget* pTarget = RImplementation.Target;

    // Clear the color buffer to zero: the whole of it, or the rectangle every pass below reads.
    pTarget->u_setrt(RCache, RT[RRT_RayDataTex], nullptr, nullptr, nullptr); // LDR RT
    if (!m_bScissor)
        RCache.ClearRT(RT[RRT_RayDataTex], {});
    RImplementation.rmNormal(RCache);
    if (m_bScissor)
    {
        RCache.set_Element(m_RendererTechnique[RS_QuadClear]);
        PrepareCBuffer(FluidData, Device.dwRenderWidth, Device.dwRenderHeight);
        RCache.set_Scissor(&m_rcClear);
        DrawScreenQuad();
        // The box's faces are drawn as they always were: they lie inside the rectangle.
        RCache.set_Scissor(nullptr);
    }

    RCache.set_Element(m_RendererTechnique[RS_CompRayData_Back]);

    PrepareCBuffer(FluidData, Device.dwRenderWidth, Device.dwRenderHeight);

    // Render volume back faces
    // We output xyz=(0,-1,0) and w=min(sceneDepth, boxDepth)
    DrawBox();

    // Render volume front faces using subtractive blending
    // We output xyz="position in grid space" and w=boxDepth,
    //  unless the pixel is occluded by the scene, in which case we output xyzw=(1,0,0,0)
    pTarget->u_setrt(RCache, RT[RRT_RayDataTex], nullptr, nullptr, nullptr); // LDR RT
    RCache.set_Element(m_RendererTechnique[RS_CompRayData_Front]);
    PrepareCBuffer(FluidData, Device.dwRenderWidth, Device.dwRenderHeight);

    // Render
    DrawBox();
}

void CFluidRenderer::ComputeEdgeTexture(const CFluidData &FluidData)
{
    CRenderTarget* pTarget = RImplementation.Target;
    pTarget->u_setrt(RCache, RT[RRT_RayDataTexSmall], nullptr, nullptr, nullptr); // LDR RT
    RCache.set_Element(m_RendererTechnique[RS_QuadDownSampleRayDataTexture]);

    // First setup viewport to match the size of the destination low-res texture
    RImplementation.rmNormal(RCache);

    PrepareCBuffer(FluidData, m_iRenderTextureWidth, m_iRenderTextureHeight);

    // Downsample the rayDataTexture to a new small texture, simply using point sample (no filtering)
    if (m_bScissor)
        RCache.set_Scissor(&m_rcSmall);
    DrawScreenQuad();

    // Create an edge texture, performing edge detection on 'rayDataTexSmall'
    pTarget->u_setrt(RCache, RT[RRT_EdgeTex], nullptr, nullptr, nullptr); // LDR RT
    RCache.set_Element(m_RendererTechnique[RS_QuadEdgeDetect]);
    PrepareCBuffer(FluidData, m_iRenderTextureWidth, m_iRenderTextureHeight);

    // Render (the element took the scissor test off: the edges inside the volume's box again, as the texture they
    // are found in)
    if (m_bScissor)
        RCache.set_Scissor(&m_rcSmall);
    DrawScreenQuad();
}

void CFluidRenderer::DrawScreenQuad()
{
    RCache.set_Geometry(m_GeomQuadVertex);
    RCache.Render(gvk::PT_TRIANGLESTRIP, 0, 2);
}

void CFluidRenderer::DrawBox()
{
    RCache.set_Geometry(m_GeomGridBox);
    RCache.Render(gvk::PT_TRIANGLELIST, 0, 0, m_iGridBoxVertNum, 0, m_iGridBoxFaceNum);
}

void CFluidRenderer::CalculateLighting(const CFluidData& FluidData, FogLighting& LightData)
{
    m_lstRenderables.clear();

    LightData.Reset();

    const CFluidData::Settings& VolumeSettings = FluidData.GetSettings();

    Fvector4 hemi_color = g_pGamePersistent->Environment().CurrentEnv.hemi_color;
    // hemi_color.mul(0.2f);
    hemi_color.mul(VolumeSettings.m_fHemi);
    LightData.m_vLightIntencity.set(hemi_color.x, hemi_color.y, hemi_color.z);
    LightData.m_vLightIntencity.add(g_pGamePersistent->Environment().CurrentEnv.ambient);

    const Fmatrix& Transform = FluidData.GetTransform();

    Fbox box;
    box.vMin = Fvector3().set(-0.5f, -0.5f, -0.5f);
    box.vMax = Fvector3().set(0.5f, 0.5f, 0.5f);
    box.xform(Transform);
    Fvector3 center;
    Fvector3 size;
    box.getcenter(center);
    box.getradius(size);

    // Traverse object database
    g_pGamePersistent->SpatialSpace.q_box(m_lstRenderables,
        0, // ISpatial_DB::O_ORDERED,
        STYPE_LIGHTSOURCE, center, size);

    //  A wood fire lights its own smoke in the march (da_fr_b), by how hot the smoke still is. The lamp the game
    //  stands in the fire is the same light a second time, and it burns on for a second and a half after the fire
    //  is put out, on the steam off the doused bed. Only that lamp: it stands over the fuel bed, and a torch
    //  carried past the fire is another light.
    const bool own_light = VolumeSettings.m_SimulationType == CFluidData::ST_DA_FIRE &&
        VolumeSettings.m_DaFire.m_fCeiling > 0.f;
    const float own_r = VolumeSettings.m_DaFire.m_fRadius * VolumeSettings.m_DaFire.m_fCellMetres + 0.25f;

    // Determine visibility for dynamic part of scene
    for (ISpatial* spatial : m_lstRenderables)
    {
        // Light
        light* pLight = (light*)spatial->dcast_Light();
        VERIFY(pLight);

        if (pLight->flags.bStatic)
            continue;
        if (own_light && box.contains(pLight->position) &&
            _sqr(pLight->position.x - Transform.c.x) + _sqr(pLight->position.z - Transform.c.z) < own_r * own_r)
            continue;

        float d = pLight->position.distance_to(Transform.c);

        float R = pLight->range + _max(size.x, _max(size.y, size.z));
        if (d >= R)
            continue;

        Fvector3 LightIntencity;

        LightIntencity.set(pLight->color.r, pLight->color.g, pLight->color.b);

        // LightIntencity.mul(0.5f);

        // if (!pLight->flags.bStatic)
        //	LightIntencity.mul(0.5f);

        float r = pLight->range;
        float a = clampr(1.f - d / (r + EPS), 0.f, 1.f) * (pLight->flags.bStatic ? 1.f : 2.f);

        LightIntencity.mul(a);

        LightData.m_vLightIntencity.add(LightIntencity);
    }

    // LightData.m_vLightIntencity.set( 1.0f, 0.5f, 0.0f);
    // LightData.m_vLightIntencity.set( 1.0f, 1.0f, 1.0f);
}

void CFluidRenderer::PrepareCBuffer(const CFluidData &FluidData, u32 RTWidth, u32 RTHeight)
{
    static shared_str strZNear("ZNear");
    static shared_str strZFar("ZFar");
    static shared_str strGridScaleFactor("gridScaleFactor");
    static shared_str strEyeOnGrid("eyeOnGrid");
    static shared_str strWorldViewProjection("WorldViewProjection");
    static shared_str strInvWorldViewProjection("InvWorldViewProjection");
    static shared_str strRTWidth("RTWidth");
    static shared_str strRTHeight("RTHeight");

    const Fmatrix& transform = FluidData.GetTransform();
    RCache.set_xform_world(transform);

    // The near and far planes are used to unproject the scene's z-buffer values
    RCache.set_c(strZNear, VIEWPORT_NEAR);
    RCache.set_c(strZFar, g_pGamePersistent->Environment().CurrentEnv.far_plane);

    const Mat4 gridWorld = LoadFloat4x4(reinterpret_cast<const Float4x4*>(&transform));
    const Mat4 View      = LoadFloat4x4(reinterpret_cast<const Float4x4*>(&RCache.xforms.m_v));
    Mat4 WorldView       = gridWorld * View;

    // The length of one of the axis of the worldView matrix is the length of longest side of the box
    //  in view space. This is used to convert the length of a ray from view space to grid space.
    float worldScale = GetX(Length3(WorldView.r[0]));
    RCache.set_c(strGridScaleFactor, worldScale);

    // We prepend the current world matrix with this other matrix which adds an offset (-0.5, -0.5, -0.5)
    //  and scale factors to account for unequal number of voxels on different sides of the volume box.
    // This is because we want to preserve the aspect ratio of the original simulation grid when
    //  raytracing through it.
    const Mat4 gridMatrix = LoadFloat4x4(reinterpret_cast<Float4x4*>(&m_gridMatrix));
    WorldView = gridMatrix * WorldView;

    // worldViewProjection is used to transform the volume box to screen space
    const Mat4 Projection = LoadFloat4x4(reinterpret_cast<const Float4x4*>(&RCache.xforms.m_p));
    const Mat4 WorldViewProjection = WorldView * Projection;
    {
        Fmatrix temp;
        StoreFloat4x4(reinterpret_cast<Float4x4*>(&temp), WorldViewProjection);
        RCache.set_c(strWorldViewProjection, temp);
    }

    // invWorldViewProjection is used to transform positions in the "near" plane into grid space
    {
        Fmatrix temp;
        const Mat4 InvWorldViewProjection = Inverse(nullptr, WorldViewProjection);
        StoreFloat4x4(reinterpret_cast<Float4x4*>(&temp), InvWorldViewProjection);
        RCache.set_c(strInvWorldViewProjection, temp);
    }

    {
        // Compute the inverse of the worldView matrix
        const Mat4 WorldViewInv = Inverse(nullptr, WorldView);

        // Compute the eye's position in "grid space" (the 0-1 texture coordinate cube)
        const Vec4 EyeInGridSpace = Transform3(Set(0, 0, 0, 0), WorldViewInv);
        Fvector4 temp;
        StoreFloat4(reinterpret_cast<Float4*>(&temp), EyeInGridSpace);
        RCache.set_c(strEyeOnGrid, temp);
    }

    RCache.set_c(strRTWidth, (float)RTWidth);
    RCache.set_c(strRTHeight, (float)RTHeight);
}
} // namespace xray::render::RENDER_NAMESPACE
