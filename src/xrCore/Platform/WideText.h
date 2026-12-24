// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Text for the calls of Windows, which take UTF-16, and only of its build. The code pages of the game's own texts are
// xrCore/Text/CodePage.h.
#pragma once

#include <string>
#include <string_view>

namespace Platform
{
std::wstring Widen(std::string_view utf8);
std::string Narrow(std::wstring_view text); // to UTF-8

// The same with the code page of the system, which the paths of the game are in.
std::wstring WidenAnsi(std::string_view text);
std::string NarrowAnsi(std::wstring_view text);
} // namespace Platform
