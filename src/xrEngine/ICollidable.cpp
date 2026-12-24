#include "stdafx.h"
#include "ICollidable.h"
#include "xr_collide_form.h"

void destroy_collision_form(ICollisionForm*& form) { xr_delete(form); }
