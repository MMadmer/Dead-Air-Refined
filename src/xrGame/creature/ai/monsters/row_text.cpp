// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/row_text.h"
#include "xrNet/Text.h"

namespace RowText
{
std::string_view next(std::string_view& text, char separator)
{
    const size_t end = text.find(separator);
    const std::string_view part = Net::Trim(text.substr(0, end));
    text = end == text.npos ? std::string_view{} : Net::Trim(text.substr(end + 1));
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
