// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "CollideClasses.h"

namespace
{
CGID s_free_group = 0;
}

CGID RegisterGroup() { return s_free_group++; }
void forget_groups() { s_free_group = 0; }
