#include "stdafx.h"

#include <SDL3/SDL_loadso.h>

#include "ModuleLookup.hpp"

namespace XRay
{
ModuleHandle::ModuleHandle(const bool dontUnload) : handle(nullptr), dontUnload(dontUnload) {}

ModuleHandle::ModuleHandle(pcstr moduleName, bool dontUnload /*= false*/) : handle(nullptr), dontUnload(dontUnload)
{
    this->Open(moduleName);
}

ModuleHandle::~ModuleHandle()
{
    Close();
}

void* ModuleHandle::Open(pcstr moduleName)
{
    if (IsLoaded())
        Close();

    Log("Loading module:", moduleName);

    xr_string buf(moduleName);
    buf += ".dll";

    pcstr error = nullptr;
    handle = SDL_LoadObject(buf.c_str());
    if (!handle)
        error = SDL_GetError();

    if (!handle)
    {
        Log("! Failed to load module:", moduleName);
        if (error)
            Log("!", error);
    }

    return handle;
}

void ModuleHandle::Close()
{
    if (dontUnload || !handle)
        return;

    SDL_UnloadObject(static_cast<SDL_SharedObject*>(handle));
    handle = nullptr;
}

bool ModuleHandle::IsLoaded() const
{
    return handle != nullptr;
}

void* ModuleHandle::operator()() const
{
    return handle;
}

void* ModuleHandle::GetProcAddress(pcstr procName) const
{
    pcstr error = nullptr;
    const auto proc = reinterpret_cast<void*>(SDL_LoadFunction(static_cast<SDL_SharedObject*>(handle), procName));
    if (!proc)
        error = SDL_GetError();

    if (!proc)
    {
        Log("! Failed to load function from module:", procName);
        if (error)
            Log("!", error);
    }

    return proc;
}
} // namespace XRay
