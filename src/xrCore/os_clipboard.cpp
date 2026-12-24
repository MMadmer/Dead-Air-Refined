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
    const bool copied = SDL_SetClipboardText(alreadyUTF8 ? buf : PageToUtf8(buf).c_str());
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

    // A line has no room for what is no letter: a line break, a tabulation, the page's unused byte.
    const size_t length = std::min(string.size(), buffer_size - 1);
    std::transform(string.begin(), string.begin() + length, buffer, [](const char c) { return u8(c) < ' ' || c == 0x7F || u8(c) == 0x98 ? ' ' : c; });
    buffer[length] = 0;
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
