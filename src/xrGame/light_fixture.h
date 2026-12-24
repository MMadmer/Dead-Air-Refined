// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/Render.h"

class CLAItem;
class IGameObject;
class IKinematics;

// A light an object carries: a lamp, a searchlight, a headlight, a creature's or an anomaly's glow. One light of the
// renderer, or two, burn together in one colour, constant or read from a colour track, and stand at bones of the
// object's model. The owner describes the fixture once and switches it. In one pass a frame, once the objects have moved,
// whatever burns follows its owner and its track, and the lighting quality is applied.
class LightFixture final : Noncopyable
{
public:
    struct Light
    {
        ref_light render;
        u16 bone{u16(-1)}; // of the model, or none: it stands at the object itself
    };

    Light main;
    Light ambient; // a second light round the first, or none

    LightFixture() = default;
    ~LightFixture() { destroy(); }

    // Makes the main light, put out and white.
    IRender_Light& create(IRender_Light::LT type);
    // Makes the light a section describes with its `light_*` keys: range, brightness, angle, shadow, volumetric, texture,
    // color and color_animmator.
    IRender_Light& create(IRender_Light::LT type, pcstr section);
    // Makes the ambient one: a point light of that share of the fixture's colour.
    IRender_Light& create_ambient(float share);
    void destroy();

    void set_color(const Fcolor& color);
    void set_color(const CLAItem* track, float brightness);
    // The ambient light stands for the light the walls throw back: it burns from the third lighting quality on, and the
    // main light keeps `main_share` of the colour while it does.
    void set_bounce(float main_share);
    // At the highest lighting quality only.
    void set_volumetric(bool wanted);
    // The main light's bone holds the lit bulb: it is seen while the fixture burns.
    void set_bulb() { m_bulb = true; }

    // From now on it stands where its owner does. `animated`: the bones move against the owner as well.
    void follow(IGameObject& owner, bool animated);

    // Puts the fixture into the state asked for, whatever it was in.
    void set(bool on);
    bool burns() const { return m_on; }
    // Places it by hand: it follows nobody, or its owner's bones have moved by physics.
    void place(const Fmatrix& object, IKinematics* model = nullptr);

    static void update_all();

private:
    void burn(bool on);
    void place();
    void apply_quality();
    void apply_color();
    bool bounces() const;

    IGameObject* m_owner{};
    Fmatrix m_object; // where the owner stood when the lights were placed
    const CLAItem* m_track{};
    Fcolor m_color{1.f, 1.f, 1.f, 1.f};
    float m_brightness{1.f};
    float m_main_share{1.f}; // of the colour, while the ambient light stands for a bounce
    float m_ambient_share{1.f};
    u32 m_place{};           // among the burning ones
    bool m_on{};
    bool m_animated{};
    bool m_bounce{};
    bool m_volumetric{};
    bool m_bulb{};
};
