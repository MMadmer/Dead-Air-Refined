// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xr_3da/Program.h"

#include "xrCore/Text/CodePage.h"

#include <span>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <sys/file.h>

namespace
{
// One line as Windows gives it: in the text page of the game, and what holds a space stands in quotes.
xr_string line_of(const std::span<char* const> arguments)
{
    xr_string line;
    for (const std::string_view argument : arguments)
    {
        const bool quoted = argument.empty() || argument.contains(' ');
        line += line.empty() ? "" : " ";
        line += quoted ? "\"" : "";
        line += Utf8ToPage(argument, CodePage::Cyrillic);
        line += quoted ? "\"" : "";
    }
    return line;
}
} // namespace

int main(const int count, char* arguments[])
{
    // A lock every running game shares on its program's file, until it ends: what installs, updates or removes the game asks for
    // the whole of it, and does nothing while a game has files open.
    flock(open("/proc/self/exe", O_RDONLY | O_CLOEXEC), LOCK_SH | LOCK_NB);
    return run_program(line_of({arguments + 1, static_cast<size_t>(count - 1)}).c_str());
}
