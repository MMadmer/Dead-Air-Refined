// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The digests of the functions of a script (src/xrScriptEngine/script_text.hpp) over the texts of scripts that come
// from anywhere. No text breaks the reader, and one text has one digest whatever its line ends are.
#include "../fuzz.h"

#include "xrScriptEngine/script_text.hpp"

#include <cstdio>
#include <cstdlib>

namespace
{
// An input is two scripts that may reach each other: the text up to this line and the text behind it.
constexpr std::string_view border = "\n-- the other script\n";

// Not one of the engine's fatal errors: those are how a reader refuses.
[[noreturn]] void broken(const char* what, const char* function)
{
    std::printf("    life_digest: %s: %s\n", what, function);
    std::fflush(stdout);
    std::abort();
}

std::string with_returns(const std::string& text)
{
    std::string ended;
    ended.reserve(text.size() + text.size() / 16);
    for (const char letter : text)
    {
        if (letter == '\n')
            ended += '\r';
        ended += letter;
    }
    return ended;
}
} // namespace

FUZZ(life_digest)
{
    const std::string text = fuzz::text(bytes);
    const size_t at = text.find(border);
    const std::string mill = text.substr(0, at), barn = at == std::string::npos ? "" : text.substr(at + border.size());

    ScriptText::Library library, again;
    library.add("mill", mill);
    library.add("barn", barn);
    // (A carriage return of its own is a letter of a string there, and two texts are two.)
    const bool same = text.find('\r') == std::string::npos;
    again.add("barn", same ? with_returns(barn) : barn);
    again.add("mill", std::string_view("function left_by_an_older_text() end"));
    again.add("mill", same ? with_returns(mill) : mill);

    for (const pcstr name : {"mill", "barn"})
    {
        const ScriptText::Script* const script = library.script(name);
        if (!script)
            broken("is not there", name);
        for (const ScriptText::Script::Function& function : script->functions())
        {
            if (!script->find(function.name.c_str()))
                broken("is read and not found", function.name.c_str());
            const xr_string full = xr_string(name) + "." + function.name;
            xr_vector<xr_string> reached;
            const u64 digest = library.digest(full.c_str(), &reached);
            if (function.undecidable && digest)
                broken("has a digest and cannot be told", full.c_str());
            if (digest && (reached.empty() || reached.front() != full))
                broken("does not reach itself", full.c_str());
            if (digest != library.digest(full.c_str()) || digest != again.digest(full.c_str()))
                broken("has two digests", full.c_str());
        }
    }
    static_cast<void>(library.digest(text.c_str()));
}
SEEDS(life_digest)
{
    // Methods, locals, helpers of this script and of the other one, some of which reach each other.
    seeds.add(R"lua(-- the yard
local count, names = 0, { "oats", 'rye', [[barley
of two lines]] }
class "yard_gate" (object_binder)
function yard_gate:__init(obj) super(obj) self.open = false end
function yard_gate:update(delta)
	local moved = delta * 0.5 -- of a second
	if self.open and moved > 1e-3 then return is_near(self, moved) end
	for i, name in ipairs(names) do count = count + #name end
	return barn.weigh(count) ~= 0x10, not self.open
end
function is_near(gate, metres)
	while metres > 1 do metres = metres - 1 if metres == 3 then break end end
	repeat metres = metres + 1 until metres >= 2 or gate == nil
	return walk(gate, metres)
end
function walk(gate, metres) return metres ~= 0 and is_near(gate, metres - 1) or false end
-- the other script
function weigh(count) return count % 7 .. "" end
local function hidden(...) local all = { ... } return #all, select("#", ...) end
lift = function(sack) return hidden(sack, weigh(sack)) end
)lua");
    // What nobody can tell before it runs: defined twice, in a condition, by a text, over a local others change.
    seeds.add(R"lua(local rule = function() return 1 end
function twice() return 1 end
function twice() return 2 end
if level then function sometimes() return rule() end else sometimes = nil end
made = loadstring("return 1")
function over() return rule() end
function change(other) rule = other end
_G["named"] = function() return over() end
yard = { gate = function() return 3 end, [1] = function() end }
function yard.close(self) return self.gate(), yard:open() end
)lua");
    // Long brackets, escapes, numbers, a label that is a name in one version and a word in another.
    seeds.add(R"lua(--[==[ a note ]] of
several lines ]==]
function odd(goto_) local a = [==[
]]]=]]==] local b = "\065\n\"\\" .. '\'' return a .. b, 3., .5, 0xA.8p1, 1e+10, 5LL end
function cut_short(a, b
)lua");
    seeds.add("function returns()\r\n\tlocal text = 'one'\r\n\treturn text -- ends\r\nend\r\n");
}
