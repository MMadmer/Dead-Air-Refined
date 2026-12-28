#pragma once
#include "UIStatic.h"

// The frames of an animated picture: cells of its texture, from left to right and from top to bottom.
struct CUIFrames
{
    Fvector2 offset{}; // of the first frame
    Fvector2 size{};
    u32 count{1};
    u32 columns{1};
    u32 duration{1}; // of all the frames, in milliseconds

    u32 At(u32 elapsed) const
    {
        const u32 one = (duration + count - 1) / count;
        return std::min(elapsed / one, count - 1);
    }

    Frect Rect(u32 frame) const
    {
        const float x = offset.x + float(frame % columns) * size.x, y = offset.y + float(frame / columns) * size.y;
        return Frect().set(x, y, x + size.x, y + size.y);
    }
};

class CUIAnimatedStatic final : public CUIStatic
{
    using inherited = CUIStatic;

    CUIFrames m_frames;
    u32 m_frame{};
    u32 m_elapsed{}; // since the first frame, in milliseconds
    u32 m_updated{}; // when the time was last counted
    bool m_cyclic{true};
    bool m_playing{};

    void Show(u32 frame);

public:
    CUIAnimatedStatic() : CUIStatic("CUIAnimatedStatic") {}

    // Every number of them is above zero. The first frame is shown.
    void SetFrames(const CUIFrames& frames);
    // Played once, the picture returns to its first frame.
    void SetCyclic(bool cyclic) { m_cyclic = cyclic; }
    void Play();

    void Update() override;

    pcstr GetDebugType() override { return "CUIAnimatedStatic"; }
};
