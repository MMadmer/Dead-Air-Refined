#pragma once
#ifndef logH
#define logH
#include "xrCommon/xr_vector.h"
#include "xrCommon/xr_string.h"

// fwd. decl.
template <class T> struct _vector3; using Fvector = _vector3<float>;
struct Fmatrix;

#define VPUSH(a) ((a).x), ((a).y), ((a).z)

void Msg(pcstr format, ...);

void Log(pcstr msg);
void Log(pcstr msg, pcstr dop);
void Log(pcstr msg, int dop);
void Log(pcstr msg, unsigned int dop);
void Log(pcstr msg, long dop);
void Log(pcstr msg, unsigned long dop);
void Log(pcstr msg, long long dop);
void Log(pcstr msg, unsigned long long dop);
void Log(pcstr msg, float dop);
void Log(pcstr msg, const Fvector& dop);
void Log(pcstr msg, const Fmatrix& dop);


struct LogCallback
{
    using Func = void (*)(void* context, const char* s);
    Func Log;
    void* Context;

    LogCallback() : Log(nullptr), Context(nullptr) {}
    LogCallback(std::nullptr_t) : Log(nullptr), Context(nullptr) {}
    LogCallback(Func log, void* ctx) : Log(log), Context(ctx) {}
    void operator()(const char* s) { Log(Context, s); }
    operator bool() const { return !!Log; }
};

// Hears every line on the thread that says it, one line at a time.
LogCallback SetLogCB(const LogCallback& cb);
void CreateLog(bool no_log = false);
void CloseLog();
// Everything said so far belongs to the system when this returns: a program that ends in any way leaves it in the file. The
// disk is asked to take it too, and nobody waits for that.
void FlushLog();

// What the console shows: the last lines of the log, whatever thread wrote them.
size_t LogLineCount();
// Copies `count` lines from `first` on, or as many of them as there are.
void ReadLogLines(size_t first, size_t count, xr_vector<xr_string>& lines);
void ClearLogLines();

#endif
