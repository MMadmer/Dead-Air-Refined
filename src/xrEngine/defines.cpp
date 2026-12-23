#include "stdafx.h"

#ifdef DEBUG
bool bDebug = false;

#endif

// Video
DeviceMode psDeviceMode =
{
    .Monitor      = 0,
    .WindowStyle  = rsFullscreenBorderless,
    .Width        = 0,
    .Height       = 0,
    .RefreshRate  = 0,
    .BitsPerPixel = 32
};

Flags32 psDeviceFlags =
{
   rsDrawStatic | rsDrawDynamic | rsDrawDetails | rsDrawParticles
};

u32 psVSyncMode = VSyncOff;

// textures
int psTextureLOD = 1;
