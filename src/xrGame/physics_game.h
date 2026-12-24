#pragma once
#include "xrPhysics/PhysicsExternalCommon.h"

class IPhysicsObjects;

extern ContactCallbackFun* ContactShotMark;
extern ContactCallbackFun* CharacterContactShotMark;

IPhysicsObjects& physics_objects(); // those of the level
