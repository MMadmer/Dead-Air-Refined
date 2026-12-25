// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/definitions.h"

// The infos, or the functions of the scripts, that a task or a step of it goes by.
struct TaskEnds
{
    // It is over when all of them say so.
    xr_vector<shared_str> complete;
    xr_vector<shared_str> fail;
    // What follows then.
    xr_vector<shared_str> on_complete;
    xr_vector<shared_str> on_fail;
};

struct ObjectiveDefinition
{
    shared_str text;
    shared_str article; // of the encyclopedia
    shared_str spot; // its kind on the map
    shared_str spot_hint;
    shared_str story_object; // the name of its story id: where the spot is
    bool spot_hidden{};
    TaskEnds infos;
    TaskEnds functions;
};

struct TaskDefinition
{
    shared_str id;
    shared_str title;
    shared_str icon;
    u32 priority{};
    xr_vector<ObjectiveDefinition> objectives; // the first is the task itself, the others are its steps
};

const Definitions<TaskDefinition>& task_definitions();
void read_tasks();
void forget_tasks();
