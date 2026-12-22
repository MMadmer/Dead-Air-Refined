#pragma once

#include "xr_3da/resource.h"

#include <SDL3/SDL.h>

inline HANDLE ExtractImage(int idx, UINT type)
{
    return LoadImage(GetModuleHandle(nullptr), MAKEINTRESOURCE(idx),
        type, 0, 0, LR_CREATEDIBSECTION);
}

inline void ExtractAndSetWindowIcon(SDL_Window* wnd, int iconIdx)
{
    const HICON icon = (HICON)ExtractImage(iconIdx, IMAGE_ICON);

    const auto hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(wnd), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    R_ASSERT2(hwnd, SDL_GetError());

    SendMessage(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    SendMessage(hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);
}
