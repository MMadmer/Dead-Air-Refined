// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Layers/Vulkan/Core/gvk_result.h"
#include "xrCore/xrDebug_macros.h"

// A call of the device the engine cannot go on without.
#define R_CHK(expr)\
    do\
    {\
        static bool ignoreAlways = false;\
        if (const gvk::Result answer = expr; !ignoreAlways && gvk::Failed(answer))\
            xrDebug::Fail(ignoreAlways, DEBUG_INFO, #expr, gvk::Text(answer));\
    } while (false)

// The same in a debug build; the call alone in a release.
#ifdef DEBUG
#define CHK_DX(expr) R_CHK(expr)
#else
#define CHK_DX(expr) expr
#endif
