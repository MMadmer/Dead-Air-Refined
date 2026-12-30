#pragma once

#include "Include/xrRender/UISequenceVideoItem.h"

namespace xray::render
{
class CUISequenceVideoItemRender : public IUISequenceVideoItem
{
public:
    CUISequenceVideoItemRender();
    void Copy(IUISequenceVideoItem& _in) override;

    bool HasTexture() override { return !!m_texture; }
    void CaptureTexture(IUIShader& shader) override;
    void ResetTexture() override { m_texture = nullptr; }
    BOOL video_IsPlaying() override { return m_texture->video_IsPlaying(); }
    void video_Sync(u32 _time) override { m_texture->video_Sync(_time); }
    void video_Play(BOOL looped, u32 _time = 0xFFFFFFFF) override { return m_texture->video_Play(looped, _time); }
    void video_Stop() override { m_texture->video_Stop(); };
private:
    CTexture* m_texture;
};
} // namespace xray::render
