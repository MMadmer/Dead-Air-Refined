#pragma once

// Of the level, and of the depth under it where things are taken to be lost.
extern Fbox phBoundaries;

inline bool PhOutOfBoundaries(const Fvector& v) { return v.y < phBoundaries.vMin.y; }

