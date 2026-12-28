// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Person.h"

ui::Query<std::optional<ui::PersonView>, u16>& ui::person()
{
    static Query<std::optional<PersonView>, u16> made;
    return made;
}

ui::Query<std::optional<ui::WarView>>& ui::war()
{
    static Query<std::optional<WarView>> made;
    return made;
}
