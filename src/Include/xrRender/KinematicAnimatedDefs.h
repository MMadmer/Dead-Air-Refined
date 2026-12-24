#pragma once

#include "xrCore/Animation/SkeletonMotionDefs.hpp"
#include "xrCore/FixedVector.h"

// consts
const u32 MAX_BLENDED = 16;
const u32 MAX_CHANNELS = 4;

const u32 MAX_BLENDED_POOL = (MAX_BLENDED * MAX_PARTS * MAX_CHANNELS);
class CBlend;
using BlendSVec = svector<CBlend*, MAX_BLENDED * MAX_CHANNELS>; //*MAX_CHANNELS
using BlendSVecIt = BlendSVec::iterator;
using BlendSVecCIt = BlendSVec::const_iterator;
