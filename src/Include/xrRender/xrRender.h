#pragma once

#include "xrEngine/EngineAPI.h"

// The game's one renderer module, R6 (Vulkan).
#ifdef XRAY_STATIC_BUILD
#    define XRRENDER_R6_API
#else
#    ifdef XRRENDER_R6_EXPORTS
#        define XRRENDER_R6_API XR_EXPORT
#    else
#        define XRRENDER_R6_API XR_IMPORT
#    endif
#endif

namespace xray::render
{
#ifdef XR_PLATFORM_WINDOWS
namespace render_r6
{
XRRENDER_R6_API RendererModule* GetRendererModule();
}
#endif
} // namespace xray::render
