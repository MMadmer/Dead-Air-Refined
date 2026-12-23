#include "stdafx.h"
#include "dxUISequenceVideoItem.h"
#include "dxUIShader.h"

namespace xray::render
{
dxUISequenceVideoItem::dxUISequenceVideoItem() { m_texture = nullptr; }
void dxUISequenceVideoItem::Copy(IUISequenceVideoItem& _in) { *this = *((dxUISequenceVideoItem*)&_in); }

void dxUISequenceVideoItem::CaptureTexture(IUIShader& shader)
{
    m_texture = static_cast<dxUIShader&>(shader).GetBaseTexture();
    R_ASSERT(m_texture);
    m_texture->Ready();
}
} // namespace xray::render
