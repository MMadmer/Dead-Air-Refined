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
    const bool bytes = TextPage() != CodePage::Utf8;
    const size_t length = WholeCharacters(string, buffer_size - 1);
    std::transform(string.begin(), string.begin() + length, buffer,
        [bytes](const char c) { return u8(c) < ' ' || c == 0x7F || (bytes && u8(c) == 0x98) ? ' ' : c; });
    buffer[length] = 0;
}
