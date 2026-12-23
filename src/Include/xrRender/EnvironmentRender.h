#pragma once

#include "xrCore/xrstring.h"

namespace particles_systems
{
class library_interface;
} // namespace particle_systems

namespace env
{
struct WeatherFrame;

// The textures of the sky of one key of the weather, by name.
struct SkyPictures
{
    shared_str sky;
    shared_str sky_env; // its small copy the reflections take
    shared_str clouds;

    bool operator==(const SkyPictures&) const = default;
};
} // namespace env

class CLensFlare;

// The sky as env::Sky has it drawn.
class XR_NOVTABLE IEnvironmentRender
{
public:
    virtual ~IEnvironmentRender() = 0;
    // The two skies the moment lies between, every frame, and the one that comes after them once it is time to read its
    // pictures. True when the two are up; false while pictures nobody announced are still being read, and the two shown
    // last stay up. With nothing up yet they are read at once.
    virtual bool Show(const env::SkyPictures& first, const env::SkyPictures& second, const env::SkyPictures* next) = 0;
    // Nothing is up.
    virtual void Clear() = 0;
    // The dome, and the sun on it.
    virtual void RenderSky(const env::WeatherFrame& weather, CLensFlare& sun) = 0;
    virtual void RenderClouds(const env::WeatherFrame& weather) = 0;
    virtual particles_systems::library_interface const& particles_systems_library() = 0;
};

inline IEnvironmentRender::~IEnvironmentRender() = default;
