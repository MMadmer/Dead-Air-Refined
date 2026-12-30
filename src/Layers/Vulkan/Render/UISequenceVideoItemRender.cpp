#include "stdafx.h"
#include "UISequenceVideoItemRender.h"
#include "UIShader.h"

namespace xray::render
{
CUISequenceVideoItemRender::CUISequenceVideoItemRender() { m_texture = nullptr; }
void CUISequenceVideoItemRender::Copy(IUISequenceVideoItem& _in) { *this = *((CUISequenceVideoItemRender*)&_in); }

void CUISequenceVideoItemRender::CaptureTexture(IUIShader& shader)
{
    m_texture = static_cast<CUIShader&>(shader).GetBaseTexture();
    R_ASSERT(m_texture);
    m_texture->Ready();
}
} // namespace xray::render
