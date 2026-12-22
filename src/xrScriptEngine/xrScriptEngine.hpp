#pragma once

#ifdef XRAY_STATIC_BUILD
#   define XRSCRIPTENGINE_API
#else
#   ifdef XRSCRIPTENGINE_EXPORTS
#      define XRSCRIPTENGINE_API XR_EXPORT
#   else
#      define XRSCRIPTENGINE_API XR_IMPORT
#   endif
#endif

extern "C"
{
struct lua_State;
struct lua_Debug;
}
