#pragma once

#include "DisablingParams.h"
#include "PhysicsExternalCommon.h"

// What the air takes from a body that is told nothing else (Solver::Air).
extern const float default_l_limit; // m/s
extern const float default_w_limit; // radians a second
extern const float default_k_l; // N by the square of the speed
extern const float default_k_w;
extern const float default_l_scale;
extern const float default_w_scale;

extern const float default_world_gravity; // m/s2
extern float fixed_step; // s
extern float phTimefactor; // how much faster the time of the physics goes than that of the game
