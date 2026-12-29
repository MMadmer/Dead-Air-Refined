// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "player/LessonsTold.h"

#include "xrInterface/Model/Lessons.h"

LessonsTold::LessonsTold(u16 player, pcstr section)
{
    ui::lessons().Forget();
    SaveComponents::attach(SaveComponents::Lessons, player, section, *this);
}

LessonsTold::~LessonsTold() { SaveComponents::detach(*this); }

void LessonsTold::save_state(SaveComponents::Writer& record) const
{
    const xr_vector<ui::Lessons::Memory>& told = ui::lessons().Shown();
    if (told.empty())
        return;
    record.write(u16(told.size()));
    for (const ui::Lessons::Memory& lesson : told)
    {
        const std::span id(lesson.id.c_str(), lesson.id.size());
        record.write(s16(lesson.shown));
        record.write(u16(id.size()));
        record.write(std::span(reinterpret_cast<const u8*>(id.data()), id.size()));
    }
}

void LessonsTold::load_state(SaveComponents::Reader& record, u16 /*version*/)
{
    xr_vector<ui::Lessons::Memory> told;
    for (u16 left = record.read<u16>(); left && record.good(); --left)
    {
        const s16 shown = record.read<s16>();
        const std::span<const u8> id = record.bytes(record.read<u16>());
        told.push_back({shared_str(xr_string(id.begin(), id.end()).c_str()), shown});
    }
    if (!record.good())
        return;
    for (const ui::Lessons::Memory& lesson : told)
        ui::lessons().Remember(lesson.id, lesson.shown);
}
