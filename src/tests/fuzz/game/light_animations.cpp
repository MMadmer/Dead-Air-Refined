// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The entries of lanims.xr.
#include "../fuzz.h"

#include "xrEngine/LightAnimLibrary.h"

FUZZ(light_animation)
{
    fuzz::Stream file(bytes);
    CLAItem item;
    item.Load(file, 1);
    for (float time = 0.f; time < 2.f; time += .3f)
        item.CalculateRGB(time);
    item.CalculateShare(1.f);
}
SEEDS(light_animation)
{
    CMemoryWriter file;
    file.open_chunk(1);
    file.w_stringZ("a_light");
    file.w_float(15.f);
    file.w_u32(20);
    file.close_chunk();
    file.open_chunk(2);
    file.w_u32(2);
    for (const u32 key : {0u, 0xffff0000u, 10u, 0xff00ff00u})
        file.w_u32(key);
    file.close_chunk();
    seeds.add(file);
}
