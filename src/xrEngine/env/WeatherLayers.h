// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the modules lay over the weather. An owner has one layer: some of the numbers of the moment, each with a weight. The
// layers go over the finished mix before anybody reads it (CEnvironment::Mix), one over another in the order their owners
// came, so the services, the picture and the creatures have one weather. They live as long as the level.
#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/_vector4.h"
#include "xrCore/xrstring.h"

#include <array>
#include <span>

class CEnvDescriptorMixer;

namespace env
{
class WeatherLayers
{
public:
    static size_t Most(); // layers at once

    // A colour takes the place of the weather's, a tint is a factor of it: the night stays a night under it.
    enum Key : u8
    {
        fog_color,
        fog_tint,
        sky_color,
        sky_tint,
        ambient,
        ambient_tint,
        hemi_color,
        hemi_tint,
        sun_color,
        sun_tint,
        clouds_color,
        clouds_tint,
        fog_density,
        fog_distance,
        far_plane,
        clouds,
        rain,
        sun_shafts,
        key_count
    };

    struct KeyRow
    {
        pcstr name;
        u32 numbers; // three of a colour, or one
        float least, most;
    };
    static std::span<const KeyRow, key_count> Keys(); // by Key

    struct Share
    {
        Fvector4 value{};
        float weight{}; // none of a key the layer does not name
    };
    using Shares = std::array<Share, key_count>;

    // The layer of the owner goes over into these numbers within so many seconds from what it is now. False: there are as
    // many layers as there may be.
    bool Set(const shared_str& owner, const Shares& shares, float seconds);
    // It fades, and is there no more.
    void Remove(const shared_str& owner, float seconds);
    void Clear() { m_layers.clear(); }

    void Step(float seconds);
    void Apply(CEnvDescriptorMixer& now) const;

    size_t size() const { return m_layers.size(); }

private:
    struct Layer
    {
        shared_str owner;
        Shares from, to, now;
        float passed{}, seconds{};
        bool leaves{};

        void Go(const Shares& shares, float time);
    };

    Layer* Find(const shared_str& owner);

    xr_vector<Layer> m_layers;
};
} // namespace env
