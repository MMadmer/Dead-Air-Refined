// How the next vertex of the game graph is chosen.
#pragma once

enum ESelectionType
{
    eSelectionTypeMask = u32(0),
    eSelectionTypeRandomBranching,
    eSelectionTypeDummy = u32(-1),
};
