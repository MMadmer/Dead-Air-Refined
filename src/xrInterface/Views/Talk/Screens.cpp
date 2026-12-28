// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

#include "xrInterface/Views/Talk/UIMessageBoxEx.h"
#include "xrInterface/Views/Talk/UITalkWnd.h"

namespace
{
// A model of its own: the one of the game stays as it is.
CUIWindow* make_talk(const ui::TalkDoor door, const bool voice, const size_t replies)
{
    static ui::Talk s_talk;
    s_talk.door = door;
    s_talk.voice = voice;

    const shared_str words = StringTable().translate("st_freeplay_text_yes_no");
    s_talk.history.Set({
        {.number = 1, .name = "", .text = words},
        {.number = 2, .mine = true, .name = "", .text = words},
        {.number = 3, .name = words, .look = "iconed_answer_item", .picture = "ui_inGame2_Dengi_otdani"},
    });

    xr_vector<ui::TalkReply> list;
    for (size_t i = 0; i < replies; ++i)
    {
        string16 id;
        xr_itoa(int(i), id, 10);
        list.push_back({id, i % 4 == 1 ? words : StringTable().translate("ui_st_trade")});
    }
    s_talk.replies.Set(std::move(list));
    return xr_new<CUITalkWnd>(s_talk);
}

CUIWindow* make_question(const pcstr box)
{
    auto* window = xr_new<CUIMessageBoxEx>();
    if (!window->InitMessageBox(box))
        xr_delete(window);
    return window;
}

constexpr SScreen talk_screens[] = {
    {"talk", "talk.xml", +[]() -> CUIWindow* { return make_talk(ui::TalkDoor::Trade, false, 4); }},
    {"talk_long", "talk.xml", +[]() -> CUIWindow* { return make_talk(ui::TalkDoor::Repair, false, 22); }},
    {"talk_no_door", "talk.xml", +[]() -> CUIWindow* { return make_talk(ui::TalkDoor::None, false, 3); }},
    {"talk_voice", "talk.xml", +[]() -> CUIWindow* { return make_talk(ui::TalkDoor::None, true, 8); }},
    {"question_sys_ok", "message_box_sys_ok.xml", +[]() -> CUIWindow* { return make_question("message_box_sys_ok"); }},
    {"question_sys_yes_no", "message_box_sys_yes_no.xml",
        +[]() -> CUIWindow* { return make_question("message_box_sys_yes_no"); }},
    {"question_change_level", "message_box.xml",
        +[]() -> CUIWindow* { return make_question("message_box_change_level"); }},
};
} // namespace

extern const std::span<const SScreen> g_screens_talk;
const std::span<const SScreen> g_screens_talk{talk_screens};
