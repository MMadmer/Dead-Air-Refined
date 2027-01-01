// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Delegate.h"
#include "xrEngine/Render.h"

class CLAItem;
class IGameObject;
class IKinematics;

// A light an object carries: a lamp, a torch, a searchlight, a headlight, a creature's or an anomaly's glow, a trail. One
// light of the renderer, or two, burn together in one colour, constant or read from a colour track, and stand at bones of
// the object's model. The owner describes the fixture once and switches it. In one pass a frame, once the skeletons are
// posed, whatever burns follows its owner and its track, and the lighting quality is applied.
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
    // Makes the ambient one: a point light of that share of the fixture's colour and, unless it is given a range of its own,
    // of so many times its range.
    IRender_Light& create_ambient(float share, float reach = 0.f);
    void destroy();

    void set_color(const Fcolor& color);
    void set_color(const CLAItem* track, float brightness);
    // The track is taken off, the colour of this moment stays.
    void hold_color();
    // Over the colour or the track, for what flickers.
    void set_tint(const Fcolor& tint);
    void set_range(float range);
    float range() const { return m_range; }
    // It has a reach and a colour, or a track that gives it one: as it burns it can be seen.
    bool can_be_seen() const;
    void set_ambient_range(float range);
    // The ambient light stands for the light the walls throw back: it burns from the lighting quality `bounces_from` on,
    // and the main light keeps `main_share` of the colour while it does.
    void set_bounce(float main_share);
    // Seen in the air from the lighting quality `in_the_air_from` on (configs\engine\lighting_quality.ltx).
    void set_volumetric(bool wanted);
    // The main light's bone holds the lit bulb: it is seen while the fixture burns.
    void set_bulb() { m_bulb = true; }

    using Stand = Delegate<Fmatrix()>;

    // From now on it stands where its owner does. `animated`: the bones move against the owner as well, by a motion or by
    // physics.
    void follow(IGameObject& owner, bool animated);
    // From now on it stands where it is told each time it asks, for one that no bone of its owner's model holds: a beam that
    // sways, a device in the hands.
    void follow(const Stand& stand);
    // Off the place it follows, along the axes of the world.
    void set_offset(const Fvector& offset);

    // Puts the fixture into the state asked for, whatever it was in.
    void set(bool on);
    bool burns() const { return m_on; }

    static void update_all();

private:
    void burn(bool on);
    void place(const Fmatrix& object, IKinematics* model);
    class Picture;
    void follow_owner(Picture& picture);
    void apply_quality();
    void apply_color();
    Fcolor own_color() const;
    bool bounces() const;

    IGameObject* m_owner{};
    Stand m_stand;
    Fvector m_offset{};
    Fmatrix m_object; // where the owner stood when the lights were placed
    const CLAItem* m_track{};
    Fcolor m_color{1.f, 1.f, 1.f, 1.f};
    Fcolor m_tint{1.f, 1.f, 1.f, 1.f};
    float m_brightness{1.f};
    float m_range{};
    float m_ambient_range{};
    float m_ambient_reach{}; // of the range, or 0 for a range of its own
    float m_main_share{1.f}; // of the colour, while the ambient light stands for a bounce
    float m_ambient_share{1.f};
    u32 m_place{};           // among the burning ones
    bool m_on{};
    bool m_moved{}; // against the owner
    bool m_animated{};
    bool m_bounce{};
    bool m_volumetric{};
    bool m_bulb{};
};
