// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which lessons this player has been told (ui::Lessons): each playthrough teaches anew, and its save keeps what it told.
#pragma once

#include "alife/save_components.h"

class LessonsTold final : public SaveComponents::State
{
public:
    LessonsTold(u16 player, pcstr section);
    ~LessonsTold();

    void save_state(SaveComponents::Writer& record) const override;
    void load_state(SaveComponents::Reader& record, u16 version) override;
};
