// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Words of the game as a window with colours of its own shows them: without the marks of colour a text may carry.
#pragma once

#include "xrEngine/StringTable/StringTable.h"
#include "xrEngine/TextSigns.h"

namespace ui
{
// Behind the mark "%c[...]" that begins here, or here.
[[nodiscard]] inline pcstr skipped_color(pcstr at)
{
    if (0 != strncmp(at, "%c[", 3))
        return at;
    const pcstr end = strchr(at, ']');
    return end ? end + 1 : at;
}

[[nodiscard]] inline shared_str plain_words(pcstr id)
{
    const shared_str words = StringTable().translate(id);
    if (!words.c_str() || !strstr(words.c_str(), "%c["))
        return words;
    xr_string plain;
    for (pcstr at = words.c_str(); *at;)
    {
        if (const pcstr next = skipped_color(at); next != at)
            at = next;
        else
            plain += *at++;
    }
    return plain.c_str();
}
[[nodiscard]] inline shared_str plain_words(const shared_str& id) { return plain_words(id.c_str()); }

// For words that stand on a line of their own.
[[nodiscard]] inline shared_str from_capital(const shared_str& words)
{
    if (!words.size() || (u8(*words.c_str()) >= 0x80 && TextSigns(words.c_str(), true).Utf8()))
        return words;
    xr_string raised = words.c_str();
    raised.front() = UpperOf(raised.front(), StringTable().GetCodePage());
    return raised.c_str();
}
} // namespace ui
