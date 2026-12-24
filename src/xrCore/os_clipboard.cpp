////////////////////////////////////////////////////////////////////////////
// Module : os_clipboard.cpp
// Created : 21.02.2008
// Author : Evgeniy Sokolov
// Description : os clipboard class implementation
//
// Modified : 24.07.2018
// Modified by : Xottab_DUTY
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "os_clipboard.h"
#include "Text/CodePage.h"

#include <SDL3/SDL.h>

void os_clipboard::copy_to_clipboard(pcstr buf, bool alreadyUTF8 /*= false*/)
{
    bool copied;
    if (alreadyUTF8)
    {
        copied = SDL_SetClipboardText(buf);
    }
    else
    {
        copied = SDL_SetClipboardText(PageToUtf8(buf).c_str());
    }
    if (!copied)
    {
        Msg("! Failed to copy text to the clipboard: %s", SDL_GetError());
        Log(buf);
    }
}

void os_clipboard::paste_from_clipboard(pstr buffer, size_t buffer_size)
{
    VERIFY(buffer);
    VERIFY(buffer_size > 0);

    if (!SDL_HasClipboardText())
        return;

    char* clipData = SDL_GetClipboardText();

    if (!clipData)
    {
        Msg("! Failed to paste text from the clipboard: %s", SDL_GetError());
        return;
    }

    const xr_string string = Utf8ToPage(clipData);
    SDL_free(clipData);

    strncpy_s(buffer, buffer_size, string.c_str(), buffer_size - 1);

    const size_t length = xr_strlen(buffer);
    for (size_t i = 0; i < length; ++i)
    {
        const u8 c = u8(buffer[i]);
        constexpr u8 no_break_space = 0xA0;
        if (c < ' ' || c == 0x7F || c == no_break_space)
            buffer[i] = ' ';
    }
}

void os_clipboard::update_clipboard(pcstr string)
{
    if (!string)
    {
        Log("! Why are you trying to copy nullptr to the clipboard?!");
        return;
    }

    if (!SDL_HasClipboardText())
    {
        copy_to_clipboard(string);
        return;
    }

    char* clipData = SDL_GetClipboardText();

    if (!clipData)
    {
        VERIFY3(clipData, "Failed to get text from the clipboard", SDL_GetError());
        copy_to_clipboard(string);
        return;
    }

    const xr_string stringInUTF8 = PageToUtf8(string);

    const size_t clipLength = xr_strlen(clipData);
    const size_t stringLength = stringInUTF8.size();

    const size_t bufferSize = (clipLength + stringLength + 1) * sizeof(char);

    pstr buffer = (pstr)xr_alloca(bufferSize);

    xr_strcpy(buffer, bufferSize, clipData); // copy the clipboard
    xr_strcat(buffer, bufferSize, stringInUTF8.c_str()); // copy the new string

    SDL_free(clipData);

    copy_to_clipboard(buffer, true);
}
