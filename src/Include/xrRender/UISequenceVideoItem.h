#ifndef UISequenceVideoItem_included
#define UISequenceVideoItem_included
#pragma once

class IUIShader;

class IUISequenceVideoItem
{
public:
    virtual ~IUISequenceVideoItem() { ; }
    virtual void Copy(IUISequenceVideoItem& _in) = 0;

    virtual bool HasTexture() = 0;
    // Takes the texture the shader draws.
    virtual void CaptureTexture(IUIShader& shader) = 0;
    virtual void ResetTexture() = 0;
    virtual BOOL video_IsPlaying() = 0;
    virtual void video_Sync(u32 _time) = 0;
    virtual void video_Play(BOOL looped, u32 _time = 0xFFFFFFFF) = 0;
    virtual void video_Stop() = 0;
};

#endif //	UISequenceVideoItem_included
