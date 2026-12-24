// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/row_text.h"

namespace RowText
{
std::string_view trimmed(std::string_view text)
{
    constexpr std::string_view blank = " \t";
    const size_t first = text.find_first_not_of(blank);
    if (first == text.npos)
        return {};
    return text.substr(first, text.find_last_not_of(blank) - first + 1);
}

std::string_view next(std::string_view& text, char separator)
{
    const size_t end = text.find(separator);
    const std::string_view part = trimmed(text.substr(0, end));
    text = end == text.npos ? std::string_view{} : trimmed(text.substr(end + 1));
    return part;
}

xr_string sentence(pcstr before, std::string_view word, pcstr after)
{
    xr_string text = before;
    text.append(word).append(after);
    return text;
}

bool switched(std::string_view words, bool& value, xr_string& mistake)
{
    if (words != "on" && words != off)
    {
        mistake = sentence("either \"on\" or \"off\", never \"", words, "\"");
        return false;
    }
    value = words == "on";
    return true;
}
} // namespace RowText
