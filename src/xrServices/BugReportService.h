// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

namespace BugReportService
{
enum class State : u8
{
    Idle,
    Sending,
    Succeeded,
    Failed
};

enum class Availability : u8
{
    Checking,
    Available,
    Unavailable
};

// Why a report is not sent. The technical reason goes to the log; the player is told what to do.
enum class Failure : u8
{
    None,
    Dump,    // the attachment is not made or cannot be read
    Network, // the connection brings nothing
    Server,  // the server answers, and does not take it
    Build,   // this build has no key to the server
    Unexpected
};
// The string that tells the player what to do about it.
pcstr Advice(Failure failure);

// Nothing while another report is on its way.
void Submit(pcstr title, pcstr description, pcstr attachmentPath);
State GetState();
Failure GetFailure(); // of State::Failed
void Reset();
void CheckAvailability();
Availability GetAvailability();
}
