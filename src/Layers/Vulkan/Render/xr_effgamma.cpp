#include "stdafx.h"
#include "xr_effgamma.h"
#include "Layers/Vulkan/Core/gvk_system.h"

namespace xray::render::RENDER_NAMESPACE
{
IC u16 clr2gamma(float c)
{
    int C = iFloor(c);
    clamp(C, 0, 65535);
    return u16(C);
}

void CGammaControl::GenLUT(u16* r, u16* g, u16* b, u16 count) const
{
    const float og = 1.f / (fGamma + EPS);
    const float B = fBrightness / 2.f;
    const float C = fContrast / 2.f;
    for (u16 i = 0; i < count; i++)
    {
        //	const	float	c	= 65535.f*(powf(float(i)/255, og) + fBrightness);
        const float c = (C + .5f) * powf(float(i) / 255.f, og) * 65535.f + (B - 0.5f) * 32768.f - C * 32768.f + 16384.f;
        r[i] = clr2gamma(c * cBalance.r);
        g[i] = clr2gamma(c * cBalance.g);
        b[i] = clr2gamma(c * cBalance.b);
    }
}

namespace
{
void GenOutputLUT(float fGamma, float fBrightness, float fContrast, const Fcolor& cBalance,
    const gvk::GammaControlCapabilities& GC, gvk::GammaControl& G)
{
    constexpr gvk::Rgb Offset = { 0, 0, 0 };
    constexpr gvk::Rgb Scale  = { 1, 1, 1 };
    G.Offset = Offset;
    G.Scale = Scale;

    const float DeltaCV = (GC.MaxConvertedValue - GC.MinConvertedValue);

    const float og = 1.f / (fGamma + EPS);
    const float B = fBrightness / 2.f;
    const float C = fContrast / 2.f;

    for (u32 i = 0; i < GC.NumGammaControlPoints; i++)
    {
        float c = (C + .5f) * powf(GC.ControlPointPositions[i], og) + (B - 0.5f) * 0.5f - C * 0.5f + 0.25f;

        c = GC.MinConvertedValue + c * DeltaCV;

        G.GammaCurve[i].Red = c * cBalance.r;
        G.GammaCurve[i].Green = c * cBalance.g;
        G.GammaCurve[i].Blue = c * cBalance.b;

        clamp(G.GammaCurve[i].Red, GC.MinConvertedValue, GC.MaxConvertedValue);
        clamp(G.GammaCurve[i].Green, GC.MinConvertedValue, GC.MaxConvertedValue);
        clamp(G.GammaCurve[i].Blue, GC.MinConvertedValue, GC.MaxConvertedValue);
    }
}
} // namespace

void CGammaControl::Update() const
{
    if (HW.pDevice)
    {
        gvk::GammaControlCapabilities GC;
        gvk::GammaControl G;
        gvk::Output* pOutput{};

        HRESULT hr = HW.m_pSwapChain->GetContainingOutput(&pOutput);
        // Метод выполнится успешно только в полноэкранном режиме.
        if (SUCCEEDED(hr))
        {
            hr = pOutput->GetGammaControlCapabilities(&GC);
            if (SUCCEEDED(hr))
            {
                GenOutputLUT(fGamma, fBrightness, fContrast, cBalance, GC, G);
                hr = pOutput->SetGammaControl(&G);
            }
        }

        _RELEASE(pOutput);
        if (SUCCEEDED(hr))
            return;
    }
    u16 red[256], green[256], blue[256];
    GenLUT(red, green, blue, 256);
    SDL_SetWindowGammaRamp(Device.m_sdlWnd, red, green, blue);
}
} // namespace xray::render::RENDER_NAMESPACE
