// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

#include "xrInterface/Views/Lessons/UILessonCard.h"

namespace
{
// A model of its own: the one of the game stays as it is.
CUIWindow* make_lesson(pcstr words, pcstr sign, pcstr picture, xr_vector<int>&& actions)
{
    static ui::Lessons s_lessons;
    s_lessons.card.Set(ui::LessonCard{"screen", "st_lesson_climb", words, sign, picture, std::move(actions)});
    return xr_new<CUILessonCard>(s_lessons);
}

constexpr SScreen lesson_screens[] = {
    {"lesson", "ui_lesson.xml", +[]() -> CUIWindow*
        { return make_lesson("st_lesson_lean_pad_words", "crouch", "", {kL_LOOKOUT, kR_LOOKOUT}); }},
    {"lesson_picture", "ui_lesson.xml", +[]() -> CUIWindow*
        { return make_lesson("st_lesson_climb_words", "", "ledge", {kJUMP}); }},
};
} // namespace

extern const std::span<const SScreen> g_screens_lessons;
const std::span<const SScreen> g_screens_lessons{lesson_screens};
