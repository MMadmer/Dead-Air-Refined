#include "StdAfx.h"
#include "snork.h"
#include "snork_brain.h"

#include "ai/monsters/brain_rows.h"
#include "ai/monsters/brains.h"

static const BrainKind snork_kind{"snork", Brains::common_states, BrainRows::cat};

CSnorkBrain::CSnorkBrain(CSnork* monster) : inherited(monster, snork_kind), object(monster) {}

void CSnorkBrain::entered()
{
    if (current_substate == eStateAttack)
        object->start_threaten = true;
}
