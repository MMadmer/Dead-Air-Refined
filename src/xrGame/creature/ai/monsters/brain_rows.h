// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The skills of the species of the game (skills.h): the sections [engine_mind_...] of configs\engine\minds.ltx. A
// config changes them by name.
#pragma once

#include "creature/ai/monsters/row_text.h"
#include "creature/ai/monsters/skills.h"

namespace BrainRows
{
// The rows of a section, the most important one first.
class Rows
{
    struct Sorted : RowText::Written
    {
        void Read(const Tuning::Section& in);
    };
    Tuning::Table<Sorted> m_table;

public:
    explicit Rows(pcstr section) : m_table(section) {}

    const Skills::Row* begin() const { return m_table->rows.data(); }
    const Skills::Row* end() const { return begin() + m_table->rows.size(); }
    const Skills::Row& back() const { return m_table->rows.back(); }
};

extern const Rows bloodsucker;
extern const Rows boar; // and the pseudogiant
extern const Rows burer;
extern const Rows cat; // and the snork
extern const Rows chimera;
extern const Rows controller;
extern const Rows dog;
extern const Rows flesh;
extern const Rows fracture;
extern const Rows poltergeist;
extern const Rows pseudodog;
extern const Rows psy_dog;
extern const Rows tushkano;
extern const Rows zombie;

// The choices below: "attack" and "rest".
extern const Rows attack;
extern const Rows rest;
extern const Rows poltergeist_rest;

// The round of a day, "round": of those who are about by day, and by night.
extern const Rows round_of_day;
extern const Rows round_of_night;
// The one a mind makes at a home of its own, or nothing.
std::span<const Skills::Row> round_of(std::string_view mind);

// The roles of an attack (pack.h), "squad".
extern const Rows pack;
} // namespace BrainRows
