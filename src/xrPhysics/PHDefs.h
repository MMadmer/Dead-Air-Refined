#pragma once

#include <utility>
#include "xrCommon/xr_vector.h"

class CPHElement;
class CPHJoint;
class CPhysicsShell;

// class CPHFracture;
class CShellSplitInfo;

using shell_root = std::pair<CPhysicsShell*, u16>;

using ELEMENT_STORAGE = xr_vector<CPHElement*>;
using ELEMENT_CI = xr_vector<CPHElement*>::const_iterator;
using JOINT_STORAGE = xr_vector<CPHJoint*>;
using PHSHELL_PAIR_VECTOR = xr_vector<shell_root>;
using SHELL_PAIR_RI = xr_vector<shell_root>::reverse_iterator;

using ELEMENT_RI = xr_vector<CPHElement*>::reverse_iterator;
