// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "PhysicsCommon.h"

const float default_w_limit = 9.8174770f;
const float default_l_limit = 150.f;
const float default_l_scale = 1.01f;
const float default_w_scale = 1.01f;
const float default_k_l = 0.0002f;
const float default_k_w = 0.05f;

const float default_world_gravity = 2 * 9.81f;
float fixed_step = 0.01f;
float phTimefactor = 1.f;
