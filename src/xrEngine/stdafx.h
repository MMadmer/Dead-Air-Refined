#pragma once

#include "Common/Common.hpp"

#ifndef INGAME_EDITOR
#define INGAME_EDITOR
#endif // #ifndef INGAME_EDITOR

#   define IMGUI_ENABLE_VIEWPORTS

#include "xrCore/xrCore.h"
#include "xrCore/_std_extensions.h"

#define ECORE_API

// Our headers
#include "Engine.h"
#include "defines.h"
#include "xrCore/log.h"
#include "device.h"
#include "xrCore/FS.h"

#include "xrCDB/xrXRC.h"

#include "xrSound/Sound.h"

extern ENGINE_API CInifile* pGameIni;

