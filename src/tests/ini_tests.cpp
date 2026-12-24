// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The reader of configs (xrCore, CInifile): sections, their parents and their keys are what the released engine read of the same
// files.

#include "xrCore/xrCore.h"

#include "check.h"

#include <format>
#include <memory>

namespace
{
constexpr char TEXT[] = "[base]\r\nhealth = 1.5 ; tail\r\nname = \"a;b\"\r\nflag = on\r\nlist = one, two , three\r\nalone\r\n"
                           "[other_parent]\r\ncolor = 255,128,0,64\r\nhealth = 7\r\n"
                           "[middle]:base\r\nhealth = 2\r\nposition = 1.0, 2.0, 3.5\r\n"
                           "[child]:middle,other_parent\r\nflag = off // tail\r\nName = CamelCase\r\nempty =\r\n"
                           "multi = \"first line\r\nsecond line\"\r\n"
                           "[last]\r\nn = -12";
} // namespace

TEST(ini, sections_resolve_as_released)
{
    IReader reader(const_cast<char*>(TEXT), sizeof(TEXT) - 1);
    const CInifile ini(&reader, "");
    std::string text;
    for (const char* section : {"base", "other_parent", "middle", "child", "last", "absent"})
    {
        text += std::format("[{}] {}\n", section, ini.section_exist(section));
        if (!ini.section_exist(section))
            continue;
        pcstr name = nullptr, value = nullptr;
        for (int i = 0; ini.r_line(section, i, &name, &value); ++i)
            text += std::format("  {} = {}\n", name ? name : "<null>", value ? value : "<null>");
    }
    text += std::format("{} {} {} {}\n", ini.r_float("child", "health"), ini.r_bool("child", "flag"), ini.r_bool("middle", "flag"), ini.r_s32("last", "n"));
    const Fvector position = ini.r_fvector3("child", "position");
    text += std::format("{} {} {} {:08x}\n", VPUSH(position), ini.r_color("child", "color"));

    CMemoryWriter writer;
    ini.save_as(writer);
    text.append(reinterpret_cast<const char*>(writer.pointer()), writer.size());
    tests::golden("ini/resolved.txt", text);
}

// What was made of an ini is known to be of it by its revision.
TEST(ini, a_change_gives_a_revision_of_its_own)
{
    const auto ini = [] {
        IReader reader(const_cast<char*>(TEXT), sizeof(TEXT) - 1);
        return std::make_shared<CInifile>(&reader, "");
    };
    const auto source = ini(), other = ini();
    CHECK(source->revision() && source->revision() != other->revision());

    u32 last = other->revision();
    const auto changed = [&](const char* by) {
        CHECK(other->revision() != last && other->revision() != source->revision(), "%s", by);
        last = other->revision();
    };
    CHECK(other->r_float("child", "health") == 7.f && other->revision() == last);
    other->set_readonly(false);
    other->w_string("last", "m", "1");
    changed("a line written");
    other->remove_line("last", "m");
    changed("a line removed");
    other->xms_set_line("base", "health", "3");
    changed("a line of a module");
    other->share_sections(source);
    changed("sections shared");
    other->w_string("last", "m", "1");
    changed("a line written over shared sections");
    CHECK(!source->line_exist("last", "m"));
}
