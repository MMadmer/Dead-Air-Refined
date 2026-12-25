////////////////////////////////////////////////////////////////////////////
//  Module      : ai_debug.h
//  Created     : 02.10.2001
//  Modified    : 11.11.2003
//  Author      : Oles Shihkovtsov, Dmitriy Iassenev
//  Description : Debug functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#define aiGOAP (1 << 7)
#define aiGOAPScript (1 << 17)
#define aiGOAPObject (1 << 18)

#define aiALife (1 << 5)
#define aiIgnoreActor (1 << 24)
#define aiObstaclesAvoiding (1 << 28)
#define aiObstaclesAvoidingStatic (1 << 29)
#define aiUseSmartCovers (1 << 30)
#define aiUseSmartCoversAnimationSlot (1 << 31)
extern Flags32 psAI_Flags;
