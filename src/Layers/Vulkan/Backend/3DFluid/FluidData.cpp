#include "stdafx.h"
#include "FluidData.h"
#include "FluidManager.h"
#include "xrCore/xr_token.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
const xr_token simulation_type_token[] = {
    {"Fog", CFluidData::ST_FOG},
    {"Fire", CFluidData::ST_FIRE},
    {"DaFire", CFluidData::ST_DA_FIRE},
    {nullptr, 0}
};

const xr_token emitter_type_token[] = {
    {"SimpleGaussian", CFluidEmitters::ET_SimpleGausian},
    {"SimpleDraught", CFluidEmitters::ET_SimpleDraught},
    {nullptr, 0}
};
}

gvk::Format CFluidData::m_VPRenderTargetFormats[VP_NUM_TARGETS] = {
    gvk::FORMAT_R16G16B16A16_FLOAT, // VP_VELOCITY0
    gvk::FORMAT_R16_FLOAT, // VP_PRESSURE
    //	(temperature, fuel, burn, soot) for the campfire; the stock volumes use x alone.
    gvk::FORMAT_R16G16B16A16_FLOAT // VP_COLOR
};

CFluidData::CFluidData()
{
    gvk::Texture3DDesc desc;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_RENDER_TARGET;
    desc.CPUAccessFlags = 0;
    desc.MipLevels = 1;
    desc.MiscFlags = 0;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.Width = FluidManager.GetTextureWidth();
    desc.Height = FluidManager.GetTextureHeight();
    desc.Depth = FluidManager.GetTextureDepth();

    gvk::ShaderResourceViewDesc SRVDesc;
    ZeroMemory(&SRVDesc, sizeof(SRVDesc));
    SRVDesc.ViewDimension = gvk::SRV_DIMENSION_TEXTURE3D;
    SRVDesc.Texture3D.MipLevels = 1;
    SRVDesc.Texture3D.MostDetailedMip = 0;

    for (int rtIndex = 0; rtIndex < VP_NUM_TARGETS; rtIndex++)
    {
        desc.Format = m_VPRenderTargetFormats[rtIndex];
        SRVDesc.Format = m_VPRenderTargetFormats[rtIndex];
        CreateRTTextureAndViews(rtIndex, desc);
    }
}

CFluidData::~CFluidData()
{
#ifndef MASTER_GOLD
    // Allow real-time config reload
    FluidManager.DeregisterFluidData(this);
#endif

    for (int rtIndex = 0; rtIndex < VP_NUM_TARGETS; rtIndex++)
    {
        DestroyRTTextureAndViews(rtIndex);
    }
}

void CFluidData::CreateRTTextureAndViews(int rtIndex, gvk::Texture3DDesc TexDesc)
{
    // The compute step writes every private volume as a storage image (PERF_DESIGN.md F2).
    TexDesc.BindFlags |= gvk::BIND_UNORDERED_ACCESS;

    // Create the texture
    CHK_DX(HW.pDevice->CreateTexture3D(&TexDesc, nullptr, &m_pRTTextures[rtIndex]));
    // Create the render target view

    gvk::RenderTargetViewDesc DescRT;
    DescRT.Format = TexDesc.Format;
    DescRT.ViewDimension = gvk::RTV_DIMENSION_TEXTURE3D;
    DescRT.Texture3D.FirstWSlice = 0;
    DescRT.Texture3D.MipSlice = 0;
    DescRT.Texture3D.WSize = TexDesc.Depth;

    CHK_DX(HW.pDevice->CreateRenderTargetView(m_pRTTextures[rtIndex], &DescRT, &m_pRenderTargetViews[rtIndex]));
    // Without the view the manager keeps the draw path for this volume.
    if (FAILED(HW.pDevice->CreateUnorderedAccessView(m_pRTTextures[rtIndex], nullptr, &m_pUAViews[rtIndex])))
        m_pUAViews[rtIndex] = nullptr;

    // Clear to zero
    RCache.ClearRT(m_pRenderTargetViews[rtIndex], {});
}

void CFluidData::DestroyRTTextureAndViews(int rtIndex)
{
    _RELEASE(m_pRTTextures[rtIndex]);
    _RELEASE(m_pRenderTargetViews[rtIndex]);
    _RELEASE(m_pUAViews[rtIndex]);
}

void CFluidData::Load(IReader* data)
{
    //  Version 3

    xr_string Profile;
    data->r_string(Profile);

    //  Prepare transform
    data->r(&m_Transform, sizeof(m_Transform));

    //  Read obstacles
    u32 uiObstCnt = data->r_u32();
    m_Obstacles.reserve(uiObstCnt);
    for (u32 i = 0; i < uiObstCnt; ++i)
    {
        Fmatrix ObstTransform;
        data->r(&ObstTransform, sizeof(ObstTransform));
        m_Obstacles.push_back(ObstTransform);
    }

    ParseProfile(Profile);
}

void CFluidData::InitProcedural(const Fmatrix& transform, const Settings& settings)
{
    m_Transform = transform;
    m_Settings = settings;
    m_Obstacles.clear();
    m_Emitters.clear();
}

bool CFluidData::ProfileReads(const xr_string& Profile, xr_string& why)
{
    // a volume simulates every emitter each frame: more than this is no profile of a fog
    constexpr u32 max_emitters = 64;
    string_path fn;
    FS.update_path(fn, "$game_config$", Profile.c_str());
    CInifile ini(fn, TRUE, TRUE, FALSE);
    if (!ini.section_exist("volume") || !ini.line_exist("volume", "EmittersNum"))
    {
        why = "it has no [volume] with EmittersNum";
        return false;
    }
    const u32 count = ini.r_u32("volume", "EmittersNum");
    if (count > max_emitters)
    {
        why = "it names more emitters than a volume takes";
        return false;
    }
    static const pcstr always[] = {
        "Type", "Radius", "Sigma", "FlowDirection", "FlowSpeed", "Density", "ApplyDensity", "ApplyImpulse"};
    static const pcstr draught[] = {"DraughtPeriod", "DraughtPhase", "DraughtAmp"};
    for (u32 i = 0; i < count; ++i)
    {
        string32 section;
        xr_sprintf(section, "emitter%02u", i);
        const auto lacks = [&](pcstr key) {
            if (ini.line_exist(section, key))
                return false;
            why = "[";
            why += section;
            why += "] has no ";
            why += key;
            return true;
        };
        if (!ini.section_exist(section))
        {
            why = "it has no [";
            why += section;
            why += "]";
            return false;
        }
        for (pcstr key : always)
            if (lacks(key))
                return false;
        if (!ini.line_exist(section, "Position") && lacks("WorldPosition"))
            return false;
        if (ini.r_token(section, "Type", emitter_type_token) == CFluidEmitters::ET_SimpleDraught)
            for (pcstr key : draught)
                if (lacks(key))
                    return false;
    }
    return true;
}

void CFluidData::ParseProfile(const xr_string& Profile)
{
    string_path fn;
    FS.update_path(fn, "$game_config$", Profile.c_str());

    CInifile ini(fn, TRUE, TRUE, FALSE);

    Msg("Reading fog volume config: %s", fn);

    m_Settings.m_SimulationType = ST_FOG;
    m_Settings.m_fHemi = 0.2f;
    m_Settings.m_fConfinementScale = 0.06f;
    m_Settings.m_fDecay = 0.994f;
    m_Settings.m_fGravityBuoyancy = 0.0f;

    Fmatrix WorldToFluid;
    {
        Fmatrix InvFluidTranform;
        Fmatrix Scale;
        Fmatrix Translate;
        Fmatrix TranslateScale;
        //  Convert to 0..intDim space since it is used by simulation
        // Scale.scale((float)m_iTextureWidth-1, (float)m_iTextureHeight-1, (float)m_iTextureDepth-1);
        // Translate.translate(0.5, 0.5, 0.5);
        // It seems that y axis is inverted in fluid simulation, so shange maths a bit
        Fvector vGridDim;
        vGridDim.set((float)FluidManager.GetTextureWidth(), (float)FluidManager.GetTextureHeight(),
            (float)FluidManager.GetTextureDepth());
        Scale.scale(vGridDim.x - 1, -(vGridDim.y - 1), vGridDim.z - 1);
        Translate.translate(0.5, -0.5, 0.5);
        //  Actually it is mul(Translate, Scale).
        //  Our matrix multiplication is not correct.
        TranslateScale.mul(Scale, Translate);
        InvFluidTranform.invert(m_Transform);
        WorldToFluid.mul(TranslateScale, InvFluidTranform);
    }

    //  Read Volume data
    if (ini.line_exist("volume", "Type"))
        m_Settings.m_SimulationType = (SimulationType)ini.r_token("volume", "Type", simulation_type_token);

    if (ini.line_exist("volume", "Hemi"))
        m_Settings.m_fHemi = ini.r_float("volume", "Hemi");

    if (ini.line_exist("volume", "ConfinementScale"))
        m_Settings.m_fConfinementScale = ini.r_float("volume", "ConfinementScale");

    if (ini.line_exist("volume", "Decay"))
        m_Settings.m_fDecay = ini.r_float("volume", "Decay");

    if (ini.line_exist("volume", "GravityBuoyancy"))
        m_Settings.m_fGravityBuoyancy = ini.r_float("volume", "GravityBuoyancy");

    u32 iEmittersNum = ini.r_u32("volume", "EmittersNum");

    m_Emitters.clear();
    m_Emitters.resize(iEmittersNum);

    for (u32 i = 0; i < iEmittersNum; ++i)
    {
        string32 EmitterSectionName;
        CEmitter& Emitter = m_Emitters[i];

        xr_sprintf(EmitterSectionName, "emitter%02d", i);

        Emitter.m_eType = (CFluidEmitters::EmitterType)ini.r_token(EmitterSectionName, "Type", emitter_type_token);

        if (ini.line_exist(EmitterSectionName, "Position"))
            Emitter.m_vPosition = ini.r_fvector3(EmitterSectionName, "Position");
        else
        {
            Emitter.m_vPosition = ini.r_fvector3(EmitterSectionName, "WorldPosition");
            WorldToFluid.transform(Emitter.m_vPosition);
        }

        Emitter.m_fRadius = ini.r_float(EmitterSectionName, "Radius");

        Emitter.m_InvSigma_2 = ini.r_float(EmitterSectionName, "Sigma");
        VERIFY(Emitter.m_InvSigma_2 > 0);
        Emitter.m_InvSigma_2 = 1.0f / _sqr(Emitter.m_InvSigma_2);

        Emitter.m_vFlowVelocity = ini.r_fvector3(EmitterSectionName, "FlowDirection");
        float fFlowSpeed = ini.r_float(EmitterSectionName, "FlowSpeed");
        Emitter.m_vFlowVelocity.mul(fFlowSpeed);

        Emitter.m_fDensity = ini.r_float(EmitterSectionName, "Density");

        Emitter.m_bApplyDensity = ini.r_bool(EmitterSectionName, "ApplyDensity") ? true : false;
        Emitter.m_bApplyImpulse = ini.r_bool(EmitterSectionName, "ApplyImpulse") ? true : false;

        switch (Emitter.m_eType)
        {
        case CFluidEmitters::ET_SimpleDraught:
            Emitter.m_DraughtParams.m_fPeriod = ini.r_float(EmitterSectionName, "DraughtPeriod");
            Emitter.m_DraughtParams.m_fPhase = ini.r_float(EmitterSectionName, "DraughtPhase");
            Emitter.m_DraughtParams.m_fAmp = ini.r_float(EmitterSectionName, "DraughtAmp");
            VERIFY(Emitter.m_DraughtParams.m_fPeriod > 0.0001f);
            break;
        default: break;
        }
    }

#ifndef MASTER_GOLD
    // Allow real-time config reload
    FluidManager.RegisterFluidData(this, Profile);
#endif
}

#ifndef MASTER_GOLD
// Allow real-time config reload
void CFluidData::ReparseProfile(const xr_string& Profile)
{
    m_Emitters.clear();
    ParseProfile(Profile);
}
#endif // !MASTER_GOLD
} // namespace xray::render::RENDER_NAMESPACE
