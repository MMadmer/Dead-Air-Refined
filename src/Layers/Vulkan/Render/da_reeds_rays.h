// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The clumps that stand for the reed beds in the ray tracing scene (da_reeds_rays.cpp), kept by the reeds (da_reeds.cpp).
#pragma once

namespace xray::render
{
struct DaReedBed;
struct DaReedRays;

// Grown at the first call after a release; emerge: how far the culms rise per metre of water.
bool da_reeds_rays_of(const xr_vector<DaReedBed>& beds, float emerge, DaReedRays& out);
void da_reeds_rays_release();
} // namespace xray::render
