// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The reader of what a module describes (xrCore/XMS/xms_luadata.h): characters, items and the descriptions of textures,
// sounds and models are read by it.
#include "xrCore/stdafx.h"

#include "xrCore/XMS/xms_luadata.h"

#include "check.h"

namespace
{
bool read(const char* text, XMS::LuaValue& out, xr_string& error)
{
    return XMS::ReadLuaData(text, xr_strlen(text), out, error);
}

bool refused(const char* text, const char* line)
{
    XMS::LuaValue v;
    xr_string error;
    return !read(text, v, error) && error.rfind(line, 0) == 0;
}

void lift_name(XMS::LuaValue& asset)
{
    XMS::LuaValue name;
    name.type = XMS::LuaValue::String;
    name.s = "lifted";
    asset.set("name", static_cast<XMS::LuaValue&&>(name));
}
} // namespace

TEST(luadata, a_description_is_one_table)
{
    XMS::LuaValue v;
    xr_string error;
    const bool ok = read("-- a texture\nreturn {\n  tex = 1, name = 'a\\\\b', bump = { parallax = true },\n"
                         "  detail = { texture = [[d]], scale = -2.5e1 }, [\"x y\"] = false,\n"
                         "  surfaces = { { texture = \"t\" }, {}, }; [3] = 7,\n}\n",
        v, error);
    CHECK(ok && v.type == XMS::LuaValue::Table, "a description reads as one table");
    CHECK(v.number("tex", 0) == 1 && v.text("name") == "a\\b", "numbers and escaped strings");
    CHECK(v.get("bump") && v.get("bump")->flag("parallax", false), "a nested table and a boolean");
    CHECK(v.get("detail") && v.get("detail")->text("texture") == "d" &&
            v.get("detail")->number("scale", 0) == -25.0,
        "a long string and a negative exponent");
    CHECK(v.get("x y") && v.get("x y")->type == XMS::LuaValue::Bool, "a bracketed string key");
    CHECK(v.get("surfaces") && v.get("surfaces")->arr.size() == 2, "a list with a trailing separator");
    CHECK(v.get("3") && v.get("3")->n == 7, "a number key that is not the next index");
}

TEST(luadata, long_strings_are_items_of_a_list)
{
    // a long string as an item of a list, whatever its text begins with
    XMS::LuaValue v;
    xr_string error;
    const bool ok = read("return { words = { [[one]], [==[two]]]==], \"three\", [[ [four] ]] } }", v, error);
    const XMS::LuaValue* words = ok ? v.get("words") : nullptr;
    CHECK(words && words->arr.size() == 4, "long strings are items of a list");
    CHECK(words && words->arr.size() == 4 && words->arr[0].s == "one" && words->arr[1].s == "two]]" &&
            words->arr[2].s == "three" && words->arr[3].s == " [four] ",
        "each with its own text");
}

TEST(luadata, anything_but_values_is_refused_on_its_line)
{
    CHECK(refused("return { a = 1 }\nreturn 2", "line 2: "), "two values are refused, on their line");
    CHECK(refused("return {\n  a = os.exit(),\n}", "line 2: "), "a call is refused, on its line");
    CHECK(refused("return {\n\n  a = 1 + 2 }", "line 3: "), "an expression is refused, on its line");
    CHECK(refused("return { a = function() end }", "line 1: "), "a function is refused");
    CHECK(refused("return { a = 'open", "line 1: "), "an open string is refused");
    CHECK(refused("return {", "line 1: "), "an open table is refused");
}

TEST(luadata, versions_go_through_their_steps)
{
    XMS::LuaValue v;
    xr_string error, why;
    read("return { tex = 2 }", v, error);
    CHECK(!XMS::UpgradeLuaData(v, "tex", 1, nullptr, true, why) &&
            why == "made for a newer game (version 2, this game reads up to 1)",
        "a newer version is refused by name");
    read("return { name = 'x' }", v, error);
    CHECK(!XMS::UpgradeLuaData(v, "tex", 1, nullptr, true, why) && why == "the header 'tex = 1' is missing",
        "a description without its header is refused");
    CHECK(XMS::UpgradeLuaData(v, "npc", 1, nullptr, false, why), "a character without its header is version 1");
    read("return { tex = 'one' }", v, error);
    CHECK(!XMS::UpgradeLuaData(v, "tex", 1, nullptr, true, why), "a header that is no version is refused");
    read("return { tex = 1 }", v, error);
    const XMS::LuaDataStep steps[] = {lift_name};
    CHECK(XMS::UpgradeLuaData(v, "tex", 2, steps, true, why) && v.text("name") == "lifted" &&
            v.number("tex", 0) == 2,
        "an older version goes through its steps");
    read("return { tex = 2 }", v, error);
    CHECK(XMS::UpgradeLuaData(v, "tex", 2, steps, true, why) && v.text("name").empty(),
        "the current version takes no step");
}
