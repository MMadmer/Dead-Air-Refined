/****************************************************************************
 *  This file is part of PPMd project                                       *
 *  Written and distributed to public domain by Dmitry Shkarin 1997,        *
 *  1999-2001                                                               *
 *  Contents: compilation parameters and miscelaneous definitions           *
 ****************************************************************************/
#if !defined(_PPMDTYPE_H_)
#define _PPMDTYPE_H_

#include "xrCore/xr_types.h"
#include "compression_ppmd_stream.h"

const u32 PPMdSignature = 0x84ACAF8F, Variant = 'I';
const int MAX_O = 16; /* maximum allowed model order  */

/* PPMd module works with file streams via ...GETC/...PUTC macros only      */
using _PPMD_FILE = compression::ppmd::stream;
#define _PPMD_E_GETC(fp) fp->get_char()
#define _PPMD_E_PUTC(c, fp) fp->put_char((c))
#define _PPMD_D_GETC(fp) fp->get_char()
#define _PPMD_D_PUTC(c, fp) fp->put_char((c))

#endif /* !defined(_PPMDTYPE_H_) */
