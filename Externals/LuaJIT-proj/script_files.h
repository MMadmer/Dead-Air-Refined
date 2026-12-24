/* Copyright (c) 2026 Grizzly
   Released under the MIT licence, see License.txt

   Where the names of files are not those of Windows, the scripts' own open, remove and rename go through the engine
   (src/xrCore/Platform/Linux/ScriptFiles.cpp). Included before every line of LuaJIT there. */
#pragma once

/* (As lj_alloc.c, which comes after it, has it.) */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif
FILE* script_fopen(const char* path, const char* mode);
int script_remove(const char* path);
int script_rename(const char* from, const char* to);
#ifdef __cplusplus
}
#else
#define fopen(path, mode) script_fopen(path, mode)
#define remove(path) script_remove(path)
#define rename(from, to) script_rename(from, to)
#endif
