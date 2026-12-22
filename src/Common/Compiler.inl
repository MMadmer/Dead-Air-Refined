#include <intrin.h> // for __debugbreak

#define NO_INLINE               __declspec(noinline)
#define FORCE_INLINE            __forceinline
#define ALIGN(a)                __declspec(align(a))
#define DEBUG_BREAK             __debugbreak()

// XXX: remove IC/ICF/ICN
#define IC                      inline
#define ICF                     FORCE_INLINE
#define ICN                     NO_INLINE

#define UNUSED(...) (void)(__VA_ARGS__)

#define XR_ASSUME(expr) __assume(expr)

#define XR_EXPORT __declspec(dllexport)
#define XR_IMPORT __declspec(dllimport)

#define XR_NOVTABLE __declspec(novtable)

#if !defined(DEBUG) && (defined(_DEBUG) || defined(MIXED))
#define DEBUG
#endif

// We use xr_* instead of defining e.g. strupr => _strupr, since the macro definition could
// come before the std. header file declaring it, and thereby renaming that one too.
#include <malloc.h>
#define xr_alloca _alloca
#define xr_strupr _strupr
#define xr_stricmp _stricmp
#define xr_strcmpi _strcmpi
#define xr_unlink _unlink
#define xr_itoa _itoa
