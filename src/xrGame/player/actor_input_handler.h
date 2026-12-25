#pragma once

#include "xrEngine/ObjectRef.h"

class CActor;

class CActorInputHandler
{
public:
    virtual void reinit();

    virtual void install();
    virtual void install(CActor*);
    virtual void release();

    virtual bool authorized(int cmd) { return true; }
    virtual float mouse_scale_factor() { return 1.f; }
protected:
    ObjectRef<CActor> m_actor; // he may be gone before whoever holds him
};
