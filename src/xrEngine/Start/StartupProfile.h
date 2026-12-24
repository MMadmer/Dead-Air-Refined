// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How long the start takes: a line of the log for every service (Services.h) and for the parts of the long ones, up to
// the first frame of the menu.
#pragma once

void StartupProfileBegin();
// The lines are kept until there is a log to write them to.
void StartupProfileLogReady();

// A stage that lasts as long as the object.
class StartupStage
{
    pcstr m_name;
    double m_from; // milliseconds since the start
    bool m_beside;

public:
    StartupStage(pcstr name, bool beside);
    ~StartupStage();

    StartupStage(const StartupStage&) = delete;
    StartupStage& operator=(const StartupStage&) = delete;
};

// A part of the stage the primary thread is in: from its beginning, or from the checkpoint before, to now.
void StartupProfileCheckpoint(pcstr part);

void StartupProfileMenuRendered();
void StartupProfileFinishAfterPresent();
