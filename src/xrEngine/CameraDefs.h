#pragma once

#include "xrCore/Delegate.h"

struct SBaseEffector
{
    using CB_ON_B_REMOVE = Delegate<void()>;
    CB_ON_B_REMOVE m_on_b_remove_callback;
    virtual ~SBaseEffector() = 0;
};

inline SBaseEffector::~SBaseEffector() = default;

enum ECamEffectorType : int
{
    // The values are ids that scripts pass too.
    cefDemo = 0,
    // A script owns the camera outright (the ledge climb): see xrGame/object/da_script_cam.h.
    cefScriptOverride = 2,
    cefNext
};

enum EEffectorPPType : int
{
    ppeNext = 0,
};

// refs
struct CameraPose;
class CCameraBase;
class CEffectorCam;
class CEffectorPP;
