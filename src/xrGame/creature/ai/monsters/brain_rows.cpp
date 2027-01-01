// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/brain_rows.h"

#include <algorithm>

namespace BrainRows
{
namespace
{
struct Rounds
{
    xr_vector<shared_str> by_day;
    xr_vector<shared_str> by_night;

    void Read(const Tuning::Section& in)
    {
        in(by_day, "by_day");
        in(by_night, "by_night");
    }
};
const Tuning::Table<Rounds> g_rounds{"engine_mind_rounds"};
} // namespace

void Rows::Sorted::Read(const Tuning::Section& in)
{
    RowText::Written::Read(in);
    std::ranges::stable_sort(rows, std::ranges::greater{}, [](const Skills::Row& row) { return atoi(row.words); });
}

const Rows bloodsucker{"engine_mind_bloodsucker"};
const Rows boar{"engine_mind_boar"};
const Rows burer{"engine_mind_burer"};
const Rows cat{"engine_mind_cat"};
const Rows chimera{"engine_mind_chimera"};
const Rows controller{"engine_mind_controller"};
const Rows dog{"engine_mind_dog"};
const Rows flesh{"engine_mind_flesh"};
const Rows fracture{"engine_mind_fracture"};
const Rows poltergeist{"engine_mind_poltergeist"};
const Rows pseudodog{"engine_mind_pseudodog"};
const Rows psy_dog{"engine_mind_psy_dog"};
const Rows tushkano{"engine_mind_tushkano"};
const Rows zombie{"engine_mind_zombie"};
const Rows attack{"engine_mind_attack"};
const Rows rest{"engine_mind_rest"};
const Rows poltergeist_rest{"engine_mind_poltergeist_rest"};
const Rows round_of_day{"engine_mind_round_of_day"};
const Rows round_of_night{"engine_mind_round_of_night"};
const Rows pack{"engine_mind_pack"};

std::span<const Skills::Row> round_of(std::string_view mind)
{
    const auto among = [mind](const xr_vector<shared_str>& minds) {
        return std::ranges::any_of(minds, [mind](const shared_str& other) { return mind == other.c_str(); });
    };
    if (among(g_rounds->by_day))
        return round_of_day;
    if (among(g_rounds->by_night))
        return round_of_night;
    return {};
}
} // namespace BrainRows
