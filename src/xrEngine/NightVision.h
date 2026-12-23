// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

// The night vision devices. The game starts one the way it always did, by a post-process effect (.ppe); an effect the
// table of dead_air_x64_night_vision.ltx names is drawn by the renderer as an image intensifier of its own look
// (shaders/r3/da_night_vision.h), any other effect stays what its file says.
class CNightVision
{
public:
    struct SLook
    {
        float gain{4.f}; // times the light of the scene, before the tone curve
        Fvector3 tint{1.f, 1.f, 1.f}; // the phosphor, scaled to a luminance of one
        float colour{}; // the share of the scene's own colour
        float limit{0.8f}; // the brightest the phosphor gets, before the tone curve
        float noise{0.5f};
        float vignette{0.4f};
        float halo{0.5f}; // the share of the bloom round bright light
        float disturbance{1.f}; // how much an emission or a psi field shakes the picture
    };

    struct SState
    {
        SLook look;
        float level{}; // 0 - off, 1 - the device alone
        float disturbance{};
        float gain{1.f}; // of the exposure this frame
    };

    // By the name of an effect's file, with a folder and an extension or without; nullptr: no night vision.
    const SLook* Find(pcstr effect);
    // The share an effect of the zone (an emission, a psi field) disturbs a running device by, 0 for any other effect.
    float Interference(pcstr effect);

    // From the running effects, every frame; of several devices the strongest is worn.
    void Wear(const SLook& look, float factor);
    void Disturb(float strength);

    // The device of this frame, eased in and out.
    const SState& Current();

private:
    void Load();
    void Read(const CInifile& ini);

    xr_map<xr_string, SLook> m_looks;
    xr_map<xr_string, float> m_interference;
    bool m_loaded{};

    SLook m_worn;
    float m_worn_factor{};
    float m_disturbed{};
    u32 m_worn_frame{};
    u32 m_disturbed_frame{};

    SState m_state;
    u32 m_state_frame{};
};

extern CNightVision g_night_vision;
