#include "StdAfx.h"

#include "phvalide.h"
#include "MathUtils.h"
#include "IPhysicsShellHolder.h"
Fbox phBoundaries = {{1000.f, 1000.f, -1000.f}, {-1000.f, 0.f, 0.f}};

/*
    Msg(" %s	\n", msg);\
    Msg(" pos: %e,%e,%e, seems to be invalid", pos.x,pos.y,pos.z);\
    Msg("Level box: %e,%e,%e-%e,%e,%e,",bounds.x1,bounds.y1,bounds.z1,bounds.x2,bounds.y2,bounds.z2);\
    Msg("Object: %s",(obj->cName().c_str()));\
    Msg("Visual: %s",(obj->cNameVisual().c_str()));\
*/
