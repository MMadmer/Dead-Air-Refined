// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

struct lua_State;

// What the scripts have beside Lua's own libraries: `lfs`, `marshal`, `pack`, more functions of `string` and `table`,
// `log123`, `SetLog`, and `RvP`, which gives `math` a random generator of another kind.
void open_script_libraries(lua_State* L);
// `lfs` alone.
void open_script_files(lua_State* L);
