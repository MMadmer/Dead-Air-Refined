// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The system's headers, for what is of Windows itself and for the code of the game that still speaks in their words.
// (Asked for by a module's own precompiled header; the core, the materials and the collision do without.)
#define NOGDICAPMASKS
#define NOVIRTUALKEYCODES
#define NOSYSMETRICS
#define NOMENUS
#define NOICONS
#define NOKEYSTATES
#define NOSYSCOMMANDS
#define NOATOM
#define NOCLIPBOARD
#define NOCOLOR
#define NODRAWTEXT
#define NOKERNEL
#define NOMEMMGR
#define NOMETAFILE
#define NOOPENFILE
#define NOSCROLL
#define NOSERVICE
#define NOSOUND
#define NOWH
#define NOCOMM
#define NOKANJI
#define NOCRYPT
#define NOHELP
#define NOPROFILER
#define NODEFERWINDOWPOS
#define NOMCX
#define NOIME
#define NODESKTOP
#define NOWINDOWSTATION
#define NOSECURITY
#define NONCMESSAGES
#define NOTRACKMOUSEEVENT
#define NOMDI
#define NOWINABLE
#define NO_STATE_FLAGS

#include <windows.h>
