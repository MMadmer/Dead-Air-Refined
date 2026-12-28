// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/PdaPages.h"

ui::Tasks& ui::tasks()
{
    static Tasks made;
    return made;
}

ui::Ranks& ui::ranks()
{
    static Ranks made;
    return made;
}

ui::FactionWar& ui::faction_war()
{
    static FactionWar made;
    return made;
}

ui::Deeds& ui::deeds()
{
    static Deeds made;
    return made;
}

ui::Relations& ui::relations()
{
    static Relations made;
    return made;
}

ui::Contacts& ui::contacts()
{
    static Contacts made;
    return made;
}

ui::Encyclopedia& ui::encyclopedia()
{
    static Encyclopedia made;
    return made;
}

ui::Journal& ui::journal()
{
    static Journal made;
    return made;
}
