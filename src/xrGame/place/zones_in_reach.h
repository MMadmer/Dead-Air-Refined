// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The anomalies an instrument has in its reach.
#pragma once

#include "item/detect_list.h"
#include "place/CustomZone.h"

class ZonesInReach final : public DetectList<CCustomZone>
{
protected:
    bool feel_touch_contact(IGameObject* object) override;
};
