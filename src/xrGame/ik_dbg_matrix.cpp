#include "StdAfx.h"

#include "ik_dbg_matrix.h"

#include "ik/IKLimb.h"

u32 sdbg_state_sequence_number = 130;

IC Fmatrix& cvm(Matrix& IM) { return *((Fmatrix*)(&IM)); }
