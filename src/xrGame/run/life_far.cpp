// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch_script.h"
#include "run/life_far.h"

#include "alife/alife_simulator.h"
#include "alife/far_reader.h"
#include "alife/life_view.h"
#include "base/ai_space.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "item/Inventory.h"
#include "item/Torch.h"
#include "object/Level.h"
#include "place/ZoneCampfire.h"

#include "xrAICore/Navigation/level_graph.h"
#include "xrCore/Tuning.h"
#include "xrEngine/EffectStage.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/env/EnvironmentFrame.h"

namespace FarLifeGame
{
namespace
{
struct
{
    const CALifeSimulator* alife;
    bool lives; // there was a life to read as it began
    const FarReader* reader; // the stage's, from begin to leave
    u16 last_object;
} told{};

struct Pace
{
    u32 objects;

    void Read(const Tuning::Section& in) { in(objects, "objects", 1); }
};
const Tuning::Table<Pace> g_pace{"engine_life_pace_far"};

FarStage* stage()
{
    return g_pGamePersistent && g_pGamePersistent->HasEffects() ? &g_pGamePersistent->Effects().far_life() : nullptr;
}

// Nobody can be out of reach on a level this small.
bool has_far_places(const CALifeSimulator& alife)
{
    const Fbox& all = ai().level_graph().header().box();
    return all.vMin.distance_to_xz(all.vMax) > alife.online_distance();
}

void begin(FarStage& far_ones, const CALifeSimulator& alife)
{
    if (!has_far_places(alife))
        return;
    auto reader = std::make_unique<FarReader>(alife);
    told.reader = reader.get();
    std::vector<FarStage::FireAt> fires;
    for (const FarReader::Fire& fire : reader->camp_fires())
        fires.push_back({fire.id, fire.place});
    far_ones.begin(std::move(reader), fires);
}

bool is_lit(const CAI_Stalker& person)
{
    const auto& things = person.inventory().m_all;
    return std::any_of(things.begin(), things.end(), [](const PIItem item) {
        const CTorch* const torch = smart_cast<const CTorch*>(item);
        return torch && torch->Shines();
    });
}
} // namespace

void Leave()
{
    told = {};
    if (FarStage* const far_ones = stage())
        far_ones->leave();
}

void Tell()
{
    FarStage* const far_ones = stage();
    if (!far_ones)
        return;
    const CALifeSimulator* const alife = ai().get_level_graph() ? ai().get_alife() : nullptr;
    const CALifeSimulator* const now = alife && alife->initialized() ? alife : nullptr;
    // What was read before there was a life is read anew: the simulation alone does not know who does what.
    if (const bool lives = now && LifeView::Now(); now != told.alife || lives != told.lives)
    {
        Leave();
        told.alife = now;
        told.lives = lives;
        if (now)
            begin(*far_ones, *now);
    }
    if (!far_ones->has_begun() || !told.reader)
        return;

    constexpr u64 hour = 60 * 60 * 1000;
    far_ones->tell({told.reader->player(), told.reader->online_distance(), float(Level().GetGameTime() / hour % 24),
        env::frame().weather.far_plane, CZoneCampfire::rain_puts_out});

    for (const CZoneCampfire* const fire : CZoneCampfire::all())
        far_ones->tell_fire(fire->ID(), fire->is_on());
    if (far_ones->is_dark())
        told.last_object = g_pGameLevel->Objects.o_follow(told.last_object, g_pace->objects, [&](IGameObject& object) {
            if (const CAI_Stalker* const person = smart_cast<CAI_Stalker*>(&object))
                far_ones->tell_torch(person->ID(), person->g_Alive() && is_lit(*person));
        });
}
} // namespace FarLifeGame
