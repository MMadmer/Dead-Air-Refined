// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "parts/object_parts.h"

#include <algorithm>

// A class whose objects have these parts from the start.
template <typename Base, typename... Own>
class WithParts : public Base
{
public:
    WithParts() { (this->template add_part<Own>(), ...); }
};

template <size_t Size>
struct KindName
{
    char text[Size]{};

    consteval KindName(const char (&name)[Size]) { std::copy_n(name, Size, text); }
};

// A name for a class id and for the scripts, and behind it a class that is there already: every class of the scripts is
// a type of its own, though most of them do nothing of their own. Arguments go to the constructor of the base.
template <typename Base, KindName Name, auto... Arguments>
class ObjectKind final : public Base
{
public:
    static constexpr pcstr kind_name = Name.text;

    ObjectKind() : Base(Arguments...) {}
};
