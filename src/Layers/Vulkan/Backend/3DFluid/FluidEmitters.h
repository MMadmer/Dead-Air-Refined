#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CFluidGrid;
class CFluidData;

class CFluidEmitters
{
public:
    enum EmitterType
    {
        ET_SimpleGausian = 0,
        ET_SimpleDraught,
        ET_EmittersTypeNum
    };

    struct CEmitter
    {
        EmitterType m_eType;

        Fvector m_vPosition; //	In fluid space
        float m_fRadius;

        //	Distribution attributes
        float m_InvSigma_2; //	1/Sigma^2 for gaussian distribution

        //	Flow attributes
        Fvector m_vFlowVelocity; //	In fluid space

        //	Density attributes
        float m_fSaturation;
        float m_fDensity;

        union
        {
            struct
            {
                float m_fPeriod;
                float m_fPhase;
                float m_fAmp; //	Speed == [FlowSpeed*(1-m_fAmp)..FlowSpeed*(1+m_fAmp)]
            } m_DraughtParams;
        };

        bool m_bApplyDensity;
        bool m_bApplyImpulse;
    };

public:
    CFluidEmitters(int gridWidth, int gridHeight, int gridDepth, CFluidGrid* pGrid);
    ~CFluidEmitters();

    void RenderDensity(const CFluidData& FluidData);
    void RenderVelocity(const CFluidData& FluidData);

private:
    void InitShaders();
    void DestroyShaders();

    void ApplyDensity(const CEmitter& Emitter);
    void ApplyVelocity(const CEmitter& Emitter);

private:
    Fvector3 m_vGridDim;

    ref_selement m_EmitterTechnique[ET_EmittersTypeNum];

    CFluidGrid* m_pGrid;
};
} // namespace xray::render::RENDER_NAMESPACE
