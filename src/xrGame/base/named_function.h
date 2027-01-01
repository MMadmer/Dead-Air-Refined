// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

// A function of the scripts that a config, a script or the engine knows by name, and that a mod may have left out. `asked_by`
// says in the log who wanted it; each is told once.
void tell_missing_function(pcstr function, pcstr asked_by);

// Calls it, if it is there.
void call_named_function(pcstr function, pcstr asked_by);
