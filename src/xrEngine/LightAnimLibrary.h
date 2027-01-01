#pragma once

// A colour animation of lanims.xr: a cycle of frames with a colour for each, baked from its keys. Between two frames the
// colour goes smoothly from one to the next. Where keys stand on neighbouring frames, and from the last frame back to the
// first, it changes at once: a strobe stays a strobe.
class CLAItem
{
public:
    using KeyMap = xr_map<int, u32>;

    xr_string cName;

    void Load(IReader& F, u16 version);
    void Bake(float fps, u32 frames, const KeyMap& keys);

    u32 Frames() const { return u32(m_frames.size()); }
    float Length_sec() const { return float(m_frames.size()) / m_fps; }
    u32 Length_ms() const { return iFloor(Length_sec() * 1000.f); }

    // The colour at a moment of the endless cycle, and the same in bytes.
    Fcolor Calculate(float seconds) const { return Blend(FrameAt(seconds)); }
    u32 CalculateRGB(float seconds) const { return Bytes(FrameAt(seconds)); }
    // The middle colour of the cycle.
    const Fcolor& Steady() const { return m_steady; }
    // The colour at a share, 0..1, of a single play.
    u32 CalculateShare(float share) const { return Bytes(share * float(m_frames.size())); }

private:
    static constexpr float usual_fps = 15.f; // of a file that gives no pace

    struct Frame
    {
        u32 color;
        u32 next; // the colour it goes to until the next frame
    };

    float FrameAt(float seconds) const;
    Fcolor Blend(float frame) const;
    u32 Bytes(float frame) const;

    xr_vector<Frame> m_frames{Frame{}};
    Fcolor m_steady{};
    float m_fps{usual_fps};
};

class ELightAnimLibrary
{
    xr_vector<CLAItem> m_items;

public:
    // Null for a name the library lacks. The item stays where it is until the program ends.
    const CLAItem* FindItem(pcstr name) const;

    void OnCreate();
    void OnDestroy() { m_items.clear(); }
};

extern ELightAnimLibrary LALib;
