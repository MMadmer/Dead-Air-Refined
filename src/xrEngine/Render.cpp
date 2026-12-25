#include "stdafx.h"
#include "Render.h"

// resources
IRender_Light::~IRender_Light()
{
    if (GEnv.Render)
        GEnv.Render->light_destroy(this);
}

