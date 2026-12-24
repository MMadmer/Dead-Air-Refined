/*
** LuaJIT -- a Just-In-Time Compiler for Lua. https://luajit.org/
**
** Copyright (C) 2005-2026 Mike Pall. All rights reserved.
**
** Permission is hereby granted, free of charge, to any person obtaining
** a copy of this software and associated documentation files (the
** "Software"), to deal in the Software without restriction, including
** without limitation the rights to use, copy, modify, merge, publish,
** distribute, sublicense, and/or sell copies of the Software, and to
** permit persons to whom the Software is furnished to do so, subject to
** the following conditions:
**
** The above copyright notice and this permission notice shall be
** included in all copies or substantial portions of the Software.
**
** THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
** EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
** MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
** IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
** CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
** TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
** SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
**
** [ MIT license: https://www.opensource.org/licenses/mit-license.php ]
*/

#ifndef _LUAJIT_H
#define _LUAJIT_H

#include "lua.h"

#define LUAJIT_VERSION		"LuaJIT 2.1.ROLLING"
#define LUAJIT_VERSION_NUM	20199  /* Deprecated. */
#define LUAJIT_VERSION_SYM	luaJIT_version_2_1_ROLLING
#define LUAJIT_COPYRIGHT	"Copyright (C) 2005-2026 Mike Pall"
#define LUAJIT_URL		"https://luajit.org/"

/* Modes for luaJIT_setmode. */
#define LUAJIT_MODE_MASK	0x00ff

enum {
  LUAJIT_MODE_ENGINE,		/* Set mode for whole JIT engine. */
  LUAJIT_MODE_DEBUG,		/* Set debug mode (idx = level). */

  LUAJIT_MODE_FUNC,		/* Change mode for a function. */
  LUAJIT_MODE_ALLFUNC,		/* Recurse into subroutine protos. */
  LUAJIT_MODE_ALLSUBFUNC,	/* Change only the subroutines. */

  LUAJIT_MODE_TRACE,		/* Flush a compiled trace. */

  LUAJIT_MODE_WRAPCFUNC = 0x10,	/* Set wrapper mode for C function calls. */

  LUAJIT_MODE_MAX
};

/* Flags or'ed in to the mode. */
#define LUAJIT_MODE_OFF		0x0000	/* Turn feature off. */
#define LUAJIT_MODE_ON		0x0100	/* Turn feature on. */
#define LUAJIT_MODE_FLUSH	0x0200	/* Flush JIT-compiled code. */

/* LuaJIT public C API. */

/* Control the JIT engine. */
LUA_API int luaJIT_setmode(lua_State *L, int idx, int mode);

/* Low-overhead profiling API. */
typedef void (*luaJIT_profile_callback)(void *data, lua_State *L,
					int samples, int vmstate);
LUA_API void luaJIT_profile_start(lua_State *L, const char *mode,
				  luaJIT_profile_callback cb, void *data);
LUA_API void luaJIT_profile_stop(lua_State *L);
LUA_API const char *luaJIT_profile_dumpstack(lua_State *L, const char *fmt,
					     int depth, size_t *len);

/* Low-address arena of Windows/x64 builds without LJ_GC64. Sizes in bytes. */
typedef struct luaJIT_LowMem {
  size_t reserved;	/* Address space claimed below 2 GB at startup. */
  size_t used;		/* Part of it that Lua states hold right now. */
  size_t peak;		/* High-water mark of the above. */
  size_t outside;	/* Held below 2 GB, but outside of the arena. */
} luaJIT_LowMem;

/* Returns the number of reserved regions. Zero: this build has no arena. */
LUA_API int luaJIT_lowmem(luaJIT_LowMem *info);

/* The time the collector's implicit steps may take in a frame, in microseconds (0: no limit). Call once a frame. */
LUA_API void luaJIT_gcframe(lua_State *L, int budget_usec);

/* Steps of a cycle under way or due, for as long as a frame has time to spare. Returns the microseconds taken. */
LUA_API int luaJIT_gcspare(lua_State *L, int spare_usec);

/* The userdata at idx needs no finalizer. Call right after creating it. */
LUA_API void luaJIT_udata_nofinalize(lua_State *L, int idx);

/* Userdata whose __index is index (or __newindex is newindex) keep their members in their environment table and its
** metatable: a member is looked up raw in the environment, then raw in the environment's metatable, and one whose
** value is a C function of property is reached through the metamethod. The VM and the JIT look such a member up (and
** store one into an environment that has a metatable) themselves instead of calling the metamethod. A property whose
** third upvalue is true has a getter (its first upvalue) that the VM calls in place of __index, with the userdata and
** the key. Call once.
*/
LUA_API void luaJIT_udata_fastindex(lua_CFunction index, lua_CFunction newindex,
				    lua_CFunction property);

/* The block of the full userdata at idx whose metatable holds the index function of luaJIT_udata_fastindex() at [1],
** or NULL: one call in place of lua_touserdata, lua_getmetatable, lua_rawgeti and lua_tocfunction.
*/
LUA_API void *luaJIT_udata_instance(lua_State *L, int idx);

/* Enforce (dynamic) linker error for version mismatches. Call from main. */
LUA_API void LUAJIT_VERSION_SYM(void);

#error "DO NOT USE luajit_rolling.h -- only include build-generated luajit.h"
#endif
