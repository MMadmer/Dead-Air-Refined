#ifndef xrTheora_SurfaceH
#define xrTheora_SurfaceH
#pragma once


// refs
class CTheoraStream;

class CTheoraSurface
{
    CTheoraStream* m_rgb;
    CTheoraStream* m_alpha;

    u32 tm_start;
    u32 tm_play;
    u32 tm_total;
    bool ready;
    bool bShaderYUV2RGB;
    int prefetch;

public:
    bool playing;
    bool looped;

protected:
    void Reset();

public:
    CTheoraSurface();
    virtual ~CTheoraSurface();

    bool Valid();
    bool Load(const char* fname);

    bool Update(u32 _time);
    // Writes Width(true) by Height(true) texels, `row` texels from a row to the next.
    void DecompressFrame(u32* to, u32 row) const;
    // Frames decoded to colour (B, G, R, A in memory) rather than YUV for a shader: the loading screen's own
    // presenter has no YUV shader (da_loading_presenter.cpp).
    void DecodeToColour() { bShaderYUV2RGB = false; }

    void Play(bool _looped, u32 _time);
    void Pause(bool _pause) { playing = !_pause; }
    void Stop()
    {
        playing = false;
        Reset();
    }
    bool IsPlaying() { return playing; }
    u32 Width(bool bRealSize) const;
    u32 Height(bool bRealSize) const;
};

#endif // xrTheora_SurfaceH
