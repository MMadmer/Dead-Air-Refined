#include "StdAfx.h"
#include "console_vars.h"

#include "PhysicsCommon.h"

bool g_da_actor_allow_ladder = true;

BOOL ph_console::g_bDebugDumpPhysicsStep = 0;

float ph_console::ph_step_time = fixed_step;
