// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the files of the backend are compiled with: the engine's kernel, the device by gvk.h and what binds and draws. The
// scene's header (Render/stdafx.h) stands on this one and the frame's (Deferred/stdafx.h) on the scene's.
#pragma once

#include "Common/Common.hpp"

#include "xrEngine/stdafx.h"

#include "Layers/Vulkan/Core/gvk.h"

#include "Layers/Vulkan/Backend/HW.h"
