#pragma once

class CSoundRender_Environment;

class XR_NOVTABLE CSoundRender_Effects
{
public:
    virtual ~CSoundRender_Effects() = default;

    virtual bool initialized() const = 0;

    // The room the listener is in; without one the sources are heard dry.
    virtual void set_listener(const CSoundRender_Environment& env) = 0;
    virtual void disable_listener() = 0;

    // A new source is heard in the room from here on.
    virtual void attach_source(u32 source) = 0;

    // The highs a source loses through the walls (mB, 0 - none).
    virtual void set_source_occlusion(u32 source, int occlusion) = 0;
};
