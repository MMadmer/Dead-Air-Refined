#pragma hlsl 2021
#ifndef DA_HUD_LIGHT_H
#define DA_HUD_LIGHT_H

// First-person geometry under local lights.
//
// The HUD is rasterized through its own narrow projection into the top slice of the depth
// range, so: (a) its pixels are told apart by the hardware depth (da_first_person.h), and
// (b) their lateral eye-space position has to be rebuilt with the HUD
// field of view - the deferred decompression carries the camera's and puts a first-person
// pixel about twice as far off-axis as it is, which is why a lamp used to light the weapon
// from the wrong side. The self-shadow of the hands stays the sun's alone (hud_shadow.ps): a
// screen-space march toward each local light was tried and read as a dotted contact band.
#include "da_first_person.h"

static const float4 da_hud_light = da_frame.da_hud_light;   // HorzTan, VertTan, 2*HorzTan/w, 2*VertTan/h
// da_hud_light2 (da_first_person.h): y enabled, z normal offset (m)

bool da_hud_pixel(float2 pos2d, float view_z)
{
    [branch] if (da_hud_light2.y < 0.5f)
        return false;
    return da_first_person(int2(pos2d), view_z);
}

// Eye-space position of a first-person pixel from its (trusted) eye-space depth.
float3 da_hud_position(float2 pos2d, float Pz)
{
    return float3(Pz * (pos2d * da_hud_light.zw - da_hud_light.xy), Pz);
}

// Eye space -> the pixel the HUD projection puts it on.
float2 da_hud_project(float3 Pe)
{
    return (Pe.xy / Pe.z + da_hud_light.xy) / da_hud_light.zw;
}

#endif // DA_HUD_LIGHT_H
