/****************************************************************************
 *  This file is part of PPMd project                                       *
 *  Written and distributed to public domain by Dmitry Shkarin 1997,        *
 *  1999-2001                                                               *
 *  Contents: compilation parameters and miscelaneous definitions           *
 *  Comments: system & compiler dependent file                              *
 ****************************************************************************/
#if !defined(_PPMDTYPE_H_)
#define _PPMDTYPE_H_

#include <stdio.h>

#define _WIN32_ENVIRONMENT_
#if defined(_WIN32_ENVIRONMENT_) + 0 + 0 + 0 != 1
#error Only one environment must be defined
#endif /* defined(_WIN32_ENVIRONMENT_)+defined(_DOS32_ENVIRONMENT_)+defined(_POSIX_ENVIRONMENT_)+defined(_UNKNOWN_ENVIRONMENT_) \
          \                                                                                                                     \
          \ \                                                                                                                              \
          != 1 */
#if defined(_WIN32_ENVIRONMENT_)
#include <windows.h>
#else /* _DOS32_ENVIRONMENT_ || _POSIX_ENVIRONMENT_ || _UNKNOWN_ENVIRONMENT_ */
#include "stdafx.h"
#endif /* defined(_WIN32_ENVIRONMENT_)  */

const u32 PPMdSignature = 0x84ACAF8F, Variant = 'I';
const int MAX_O = 16; /* maximum allowed model order  */

#define _FASTCALL __fastcall
#define _STDCALL __stdcall

#define _PACK_ATTR

/* PPMd module works with file streams via ...GETC/...PUTC macros only      */
#ifndef VERIFY
#define VERIFY(a)
#define VERIFY2(a, b)
#define VERIFY_is_defined_in_ppmdtype_h
#endif // VERIFY
using u8 = unsigned char;
using u32 = unsigned int;
#include "compression_ppmd_stream.h"

#ifdef VERIFY_is_defined_in_ppmdtype_h
#undef VERIFY
#undef VERIFY2
#undef VERIFY_is_defined_in_ppmdtype_h
#endif // VERIFY_is_defined_in_ppmdtype_h

#include "compression_ppmd_stream.h"
using _PPMD_FILE = compression::ppmd::stream;
#define _PPMD_E_GETC(fp) fp->get_char()
#define _PPMD_E_PUTC(c, fp) fp->put_char((c))
#define _PPMD_D_GETC(fp) fp->get_char()
#define _PPMD_D_PUTC(c, fp) fp->put_char((c))

#endif /* !defined(_PPMDTYPE_H_) */
