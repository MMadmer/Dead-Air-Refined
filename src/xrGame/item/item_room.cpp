// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "item/item_room.h"

#include "item/inventory_item.h"
#include "object/PhysicsShellHolder.h"
#include "xrCore/Memory/Scratch.h"
#include "object/GameObject.h"

namespace item_room
{
bool greater(const PIItem item1, const PIItem item2)
{
    Ivector2 r1, r2;
    r1 = item1->GetInvGridRect().rb;
    r2 = item2->GetInvGridRect().rb;

    if (r1.x > r2.x)
        return true;

    if (r1.x == r2.x)
    {
        if (r1.y > r2.y)
            return true;

        if (r1.y == r2.y)
        {
            if (item1->object().cNameSect() == item2->object().cNameSect())
                return (item1->object().ID() > item2->object().ID());
            else
                return (item1->object().cNameSect() > item2->object().cNameSect());
        }

        return false;
    }
    return false;
}

bool fits(TIItemContainer item_list, PIItem _item, int width, int height)
{
    const ScratchScope scratch;
    ScratchVector<bool> ruck_room(scratch);
    ruck_room.resize(width * height);

    int i, j, k, m;
    int place_row = 0, place_col = 0;
    bool found_place;
    bool can_place;

    item_list.push_back(_item);
    std::sort(item_list.begin(), item_list.end(), greater);

    found_place = true;

    for (xr_vector<PIItem>::iterator it = item_list.begin(); (item_list.end() != it) && found_place; ++it)
    {
        PIItem pItem = *it;
        Ivector2 iWH = pItem->GetInvGridRect().rb;
        //проверить можно ли разместить элемент,
        //проверяем последовательно каждую клеточку
        found_place = false;

        for (i = 0; (i < height - iWH.y + 1) && !found_place; ++i)
        {
            for (j = 0; (j < width - iWH.x + 1) && !found_place; ++j)
            {
                can_place = true;

                for (k = 0; (k < iWH.y) && can_place; ++k)
                {
                    for (m = 0; (m < iWH.x) && can_place; ++m)
                    {
                        if (ruck_room[(i + k) * width + (j + m)])
                            can_place = false;
                    }
                }

                if (can_place)
                {
                    found_place = true;
                    place_row = i;
                    place_col = j;
                }
            }
        }

        //разместить элемент на найденном месте
        if (found_place)
        {
            for (k = 0; k < iWH.y; ++k)
            {
                for (m = 0; m < iWH.x; ++m)
                {
                    ruck_room[(place_row + k) * width + place_col + m] = true;
                }
            }
        }
    }

    //для какого-то элемента места не нашлось
    return found_place;
}
} // namespace item_room
