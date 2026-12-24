#pragma once
#include <string>
#include <string_view>
#include "xr_allocator.h"

// string(char)
using xr_string = std::basic_string<char, std::char_traits<char>, xr_allocator<char>>;

// Of the Latin letters alone, like every xr_strlwr.
inline void xr_strlwr(xr_string& src)
{
    for (char& c : src)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
}

[[nodiscard]] inline xr_string xr_lowered(const std::string_view text)
{
    xr_string lowered(text);
    xr_strlwr(lowered);
    return lowered;
}

inline xr_string xr_substrreplace(const xr_string& src, const xr_string& src_substr, const xr_string& dst_substr)
{
    xr_string res(src);
    while (true)
    {
        size_t pos = res.find(src_substr);
        if (pos != xr_string::npos)
        {
            res.replace(pos, src_substr.size(), dst_substr);
        }
        else
        {
            break;
        }
    }
    return res;
}

